//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "engine.hpp"

namespace micron::parallel::gpu
{
inline constexpr char __sort_source[] = R"(
#define TILE (4u * W)

// NOTE: compare ieee bits to keep subnormals on devices that flush them to zero
#if MC_FLOAT
#if MC_BITS == 32
typedef uint K;
#define INF_BITS 0x7f800000u
#else
typedef ulong K;
#define INF_BITS 0x7ff0000000000000ul
#endif
#define PAD ((K)~(K)0)

inline K order(K x) {
  K sign = (K)1 << (MC_BITS - 1);
  K mag = x & (sign - 1);
  return mag > INF_BITS ? PAD : x & sign ? sign - mag : sign + mag;
}
#else
typedef T K;
#define PAD MC_MAX
inline K order(K x) { return x; }
#endif

// NOTE: break ties in favor of the left run at every merge path intersection
#define SPLIT(name,space)                                                        \
inline uint name(space const K *a, space const K *b, uint na, uint nb, uint d) { \
  uint lo = d > nb ? d - nb : 0, hi = min(d, na);                               \
  while (lo < hi) {                                                             \
    uint m = (lo + hi) >> 1;                                                    \
    if (order(b[d - m - 1]) < order(a[m])) hi = m;                              \
    else lo = m + 1;                                                            \
  }                                                                             \
  return lo;                                                                    \
}
SPLIT(split_tile,local)
SPLIT(split_runs,global)

inline void merge_four(local const K *x, uint left, uint n, uint d, K *reg) {
  uint i = split_tile(x, x + left, left, n - left, d), j = left + d - i;
  // NOTE: clamp exhausted runs to keep all four lane loads in bounds
  for (uint r = 0; r < 4; ++r) {
    K a = x[min(i, n - 1)], b = x[min(j, n - 1)];
    uint take = (i < left) & ((j >= n) | (order(a) <= order(b)));
    reg[r] = take ? a : b;
    i += take;
    j += 1 - take;
  }
}

inline void compare_pair(K *a, K *b) {
  if (order(*b) < order(*a)) {
    K t = *b;
    *b = *a;
    *a = t;
  }
}

kernel void mc_sort_tiles(global const K *in, global K *out, uint n) {
  local K tile[TILE];
  K reg[4];
  uint i = 4 * get_global_id(0), k = 4 * get_local_id(0);
  if (i + 4 <= n) vstore4(vload4(0, in + i), 0, reg);
  else for (uint r = 0; r < 4; ++r) reg[r] = i + r < n ? in[i + r] : PAD;
  for (uint j = 0; j < 2; ++j) {
    compare_pair(reg, reg + 1);
    compare_pair(reg + 2, reg + 3);
    compare_pair(reg + 1, reg + 2);
  }

  for (uint run = 4; run < TILE; run *= 2) {
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint r = 0; r < 4; ++r) tile[k + r] = reg[r];
    barrier(CLK_LOCAL_MEM_FENCE);
    uint d = k & (2 * run - 1);
    merge_four(tile + (k - d), run, 2 * run, d, reg);
  }
  if (i + 4 <= n) vstore4(vload4(0, reg), 0, out + i);
  else for (uint r = 0; r < 4 && i + r < n; ++r) out[i + r] = reg[r];
}

kernel void mc_merge_runs(global const K *a, global const K *b, global K *out, uint total, uint run, uint adjacent) {
  local K tile[TILE];
  local uint cut[2];
  uint lane = get_local_id(0), start = TILE * get_group_id(0);
  uint base = adjacent ? start & ~(2 * run - 1) : 0;
  uint size = adjacent ? min(total - base, 2 * run) : total;
  uint na = min(size, run), nb = size - na;
  if (adjacent) {
    a += base;
    b += base + na;
  }
  uint d = start - base, count = min(TILE, size - d);
  if (lane < 2) cut[lane] = split_runs(a, b, na, nb, d + lane * count);
  barrier(CLK_LOCAL_MEM_FENCE);
  uint left = cut[1] - cut[0];
  for (uint j = lane; j < count; j += W)
    tile[j] = j < left ? a[cut[0] + j] : b[(d - cut[0]) + (j - left)];
  barrier(CLK_LOCAL_MEM_FENCE);

  uint k = 4 * lane;
  if (k >= count) return;
  K reg[4];
  merge_four(tile, left, count, k, reg);
  if (k + 4 <= count) vstore4(vload4(0, reg), 0, out + start + k);
  else for (uint r = 0; r < 4 && k + r < count; ++r) out[start + k + r] = reg[r];
}
)";

template<element T, usize W>
[[nodiscard]] i32
merge(plan<T, W> &p, const buffer<T> &left, const buffer<T> &right, buffer<T> &out, usize left_n, usize right_n) noexcept
{
  if ( !left_n && !right_n ) return 0;
  if ( &out == &left || &out == &right ) return cl::copy_overlap;
  if ( i32 e = p.check(left_n, left) ) return e;
  if ( i32 e = p.check(right_n, right) ) return e;
  const usize n = left_n + right_n;
  if ( i32 e = p.check(n, out) ) return e;
  if ( !left_n ) return right.copy_to(p.device(), out, n);
  if ( !right_n ) return left.copy_to(p.device(), out, n);
  return p.template launch<__sort_source>("mc_merge_runs", (n + 3) / 4, left.storage(), right.storage(), out.storage(), static_cast<u32>(n),
                                          static_cast<u32>(left_n), 0u);
}

template<element T, usize W>
[[nodiscard]] i32
sort(plan<T, W> &p, buffer<T> &values, usize n) noexcept
{
  if ( !n ) return 0;
  if ( i32 e = p.check(n, values) ) return e;
  if ( n == 1 ) return 0;
  constexpr usize tile = W * 4;
  if ( n > tile )
    if ( i32 e = p.reserve(n * sizeof(T)) ) return e;

  // NOTE: choose the first destination so the final pass always writes to the original buffer
  bool temporary = false;
  for ( usize run = tile; run < n; run *= 2 ) temporary = !temporary;
  const usize lanes = (n + 3) / 4;
  const auto &data = values.storage();
  const auto &scratch = p.scratch();
  if ( i32 e = p.template launch<__sort_source>("mc_sort_tiles", lanes, data, temporary ? scratch : data, static_cast<u32>(n)) ) return e;
  for ( usize run = tile; run < n; run *= 2 ) {
    const auto &src = temporary ? scratch : data;
    const auto &dst = temporary ? data : scratch;
    if ( i32 e = p.template launch<__sort_source>("mc_merge_runs", lanes, src, src, dst, static_cast<u32>(n), static_cast<u32>(run), 1u) )
      return e;
    temporary = !temporary;
  }
  return 0;
}

template<element T, usize W>
[[nodiscard]] i32
stable(plan<T, W> &p, buffer<T> &values, usize n) noexcept
{
  return sort(p, values, n);
}

template<element T, usize W>
[[nodiscard]] i32
merge(plan<T, W> &p, buffer<T> &values, usize n) noexcept
{
  return sort(p, values, n);
}
}      // namespace micron::parallel::gpu
