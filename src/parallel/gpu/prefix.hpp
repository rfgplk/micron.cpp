//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "reduce.hpp"

namespace micron::parallel::gpu
{
namespace __scan
{
enum class __mode : u32 { inclusive, exclusive, seeded };

// NOTE: processing up to eight tiles in one group avoids two extra launches for small ranges
template<usize W>
constexpr u32
__groups(u32 n) noexcept
{
  return n <= 32 * W ? 1 : (n + 4 * W - 1) / (4 * W);
}

// NOTE: all levels of the prefix tree share one allocation
template<usize W>
constexpr usize
__space(u32 n) noexcept
{
  usize entries = 0;
  while ( n > 32 * W ) {
    n = __groups<W>(n) - 1;
    entries += n;
  }
  return entries;
}
}      // namespace __scan

namespace __scans
{
// NOTE: a summary holds the last segment and whether a head discarded the incoming prefix
template<fixed_string Op, bool Segmented>
inline constexpr auto source
    = __kernel_text(fixed_string(Segmented ? "#define SEGMENTED 1\n" : "#define SEGMENTED 0\n"),
                    fixed_string(__reduce::is_sum<Op> ? "#define SUM 1\n" : "#define SUM 0\n"), __reduce::combine<Op>, fixed_string(R"(
typedef struct {
  T value;
#if SUM && MC_FLOAT
  T error;
#endif
#if SEGMENTED
  uint head;
#endif
} Node;

inline Node combine(Node a, Node b) {
#if SEGMENTED
  if (b.head) return b;
#endif
#if SUM && MC_FLOAT
  // NOTE: carry both the rounded sum and its two sum residual through every level
  T sum = a.value + b.value;
  T right = sum - a.value;
  T lost = (a.value - (sum - right)) + (b.value - right);
  T correction = isfinite(sum) ? lost + (a.error + b.error) : (T)0;
  a.value = sum + correction;
  a.error = isfinite(a.value) ? correction - (a.value - sum) : (T)0;
#else
  a.value = join(a.value, b.value);
#endif
  return a;
}

// NOTE: complete tiles emit summaries before a recursive scan supplies the incoming prefixes
kernel void mc_scan(global const T *src, global const uint *flags, global T *dst, global Node *totals,
                    uint n, uint base, uint next, T init, uint mode, uint exclusive) {
  uint g = get_group_id(0), lane = get_local_id(0);
  local Node banks[2 * W], previous;
  Node seed = {0};
  if (g && !(mode & 1)) seed = totals[next + g - 1];
  uint m = n + (exclusive == 2 && !(mode & 2));
  for (uint start = 4 * W * g; start < m; start += 4 * W) {
    uint i = start + 4 * lane;
    uint valid = i < m ? min(4u, m - i) : 0;
    Node x[4];
    uint4 heads = (uint4)0;
    if (mode & 2) {
      for (uint j = 0; j < 4; ++j) if (j < valid) x[j] = totals[base + i + j];
    } else {
      T4 v = (T4)0;
      if (i + 4 <= n) v = vload4(0, src + i);
      else for (uint j = 0; j < 4; ++j) if (i + j < n) v[j] = src[i + j];
#if SEGMENTED
      if (valid == 4) heads = vload4(0, flags + i);
      else for (uint j = 0; j < 4; ++j) if (j < valid) heads[j] = flags[i + j];
#endif
      if (!i) heads.x = 1;
      for (uint j = 0; j < 4; ++j) if (j < valid) {
        x[j] = (Node){v[j]};
        if (heads[j]) x[j] = combine((Node){init}, x[j]);
#if SEGMENTED
        x[j].head = heads[j];
#endif
      }
    }
    for (uint j = 1; j < 4; ++j) if (j < valid) x[j] = combine(x[j - 1], x[j]);
    uint idx = lane;
    Node v = {0};
    if (valid) v = valid == 4 ? x[3] : valid == 3 ? x[2] : valid == 2 ? x[1] : x[0];
    banks[idx] = v;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint d = 1; d < W; d <<= 1) {
      if (valid && lane >= d) v = combine(banks[idx - d], v);
      idx ^= W;
      banks[idx] = v;
      barrier(CLK_LOCAL_MEM_FENCE);
    }
    if (mode & 1) {
      if (lane == W - 1) totals[next + g] = v;
      return;
    }
    Node before = seed;
    if (lane && valid) before = start ? combine(before, banks[idx - 1]) : banks[idx - 1];
    if (i) for (uint j = 0; j < 4; ++j) if (j < valid) x[j] = combine(before, x[j]);
#if MC_FLOAT
    // NOTE: publish the same final prefix that seeds the next lane and the next tile
    if (valid == 4) {
      x[3] = start ? combine(seed, v) : v;
      if (lane == W - 1 && g + 1 < get_num_groups(0)) x[3] = totals[next + g];
    }
#endif
    if (mode & 2) {
      for (uint j = 0; j < 4; ++j) if (j < valid) totals[base + i + j] = x[j];
    } else {
      T4 result = (T4)0;
      for (uint j = 0; j < 4; ++j) if (j < valid)
        result[j] = exclusive ? (heads[j] ? init : j ? x[j - 1].value : before.value) : x[j].value;
      if (valid == 4) vstore4(result, 0, dst + i);
      else for (uint j = 0; j < 4; ++j) if (j < valid) dst[i + j] = result[j];
    }
    if (get_num_groups(0) > 1 || start + 4 * W >= m) break;
    if (lane == W - 1) previous = x[3];
    barrier(CLK_LOCAL_MEM_FENCE);
    seed = previous;
  }
}
)"));

template<fixed_string Op, bool Segmented, element T, usize W>
[[nodiscard]] i32
level(plan<T, W> &p, const cl::buffer &in, const cl::buffer &flags, const cl::buffer &out, const cl::buffer &totals, u32 n, u32 base,
      u32 next, T init, u32 mode, u32 exclusive) noexcept
{
  const u32 full = __scan::__groups<W>(n + (exclusive == 2 && !mode)) - 1;
  auto launch = [&](u32 groups, u32 pass) {
    return p.template launch<source<Op, Segmented>>("mc_scan", groups * W, in, flags, out, totals, n, base, next, init, pass, exclusive);
  };
  if ( full ) {
    if ( i32 e = launch(full, mode | 1u) ) return e;
    if ( i32 e = level<Op, Segmented>(p, in, flags, out, totals, full, next, next + full, init, 2, exclusive) ) return e;
  }
  return launch(full + 1, mode);
}

template<fixed_string Op, bool Exclusive, bool Segmented, bool Seeded = false, element T, usize W>
[[nodiscard]] i32
run(plan<T, W> &p, const buffer<T> &in, const buffer<u32> *heads, buffer<T> &out, usize n, T init) noexcept
{
  if ( !n ) return 0;
  if ( i32 e = p.read(n, in) ) return e;
  if ( i32 e = p.write(n, out) ) return e;
  if ( Seeded && out.size() <= n ) return cl::invalid_value;
  if constexpr ( Segmented ) {
    if ( i32 e = p.read(n, *heads) ) return e;
    if constexpr ( is_same_v<T, u32> )
      if ( heads == &out ) return cl::copy_overlap;
  }
  const usize entries = __scan::__space<W>(static_cast<u32>(n) + Seeded);
  constexpr bool compensated = __reduce::is_sum<Op> && is_floating_point_v<T>;
  constexpr usize stride = sizeof(T) * (1 + Segmented + compensated);
  if ( entries > ~usize{} / stride ) return cl::invalid_value;
  if ( entries )
    if ( i32 e = p.reserve(entries * stride) ) return e;
  const auto &totals = entries ? p.scratch() : out.storage();
  const auto &flags = Segmented ? heads->storage() : in.storage();
  return level<Op, Segmented>(p, in.storage(), flags, out.storage(), totals, static_cast<u32>(n), 0, 0, init, 0, Seeded ? 2 : Exclusive);
}
}      // namespace __scans
}      // namespace micron::parallel::gpu
