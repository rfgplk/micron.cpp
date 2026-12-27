//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "engine.hpp"

namespace micron::parallel::gpu
{
namespace __scan
{
// NOTE: four consecutive elements per lane and two alternating banks for group prefixes
inline constexpr fixed_string __body(R"(
inline V OFFSET(local V *banks, V x) {
  uint lane = get_local_id(0), idx = lane;
  banks[idx] = x;
  barrier(CLK_LOCAL_MEM_FENCE);
  for (uint d = 1; d < W; d <<= 1) {
    if (lane >= d) x += banks[idx - d];
    idx ^= W;
    banks[idx] = x;
    barrier(CLK_LOCAL_MEM_FENCE);
  }
  return lane ? banks[idx - 1] : (V)0;
}

kernel void PREFIX(global const V *src, global V *dst, global V *totals, uint n,
                   uint base, uint next, V init, uint mode) {
  uint i = 4 * get_global_id(0), m = n + (mode == 2);
  local V banks[2 * W];
  V4 x = (V4)0;
  if (i + 4 <= n) x = vload4(0, src + base + i);
  else for (uint j = 0; j < 4; ++j) if (i + j < n) x[j] = src[base + i + j];
  if (!i) x.s0 += init;
  x.s1 += x.s0;
  x.s2 += x.s1;
  x.s3 += x.s2;
  V carry = OFFSET(banks, x.s3);
  if (get_num_groups(0) > 1 && get_local_id(0) == W - 1) totals[next + get_group_id(0)] = carry + x.s3;
  if (mode) x = (V4)(i ? (V)0 : init, x.s012);
  if (get_local_id(0)) x += carry;
  if (i + 4 <= m) vstore4(x, 0, dst + base + i);
  else for (uint j = 0; j < 4; ++j) if (i + j < m) dst[base + i + j] = x[j];
}

kernel void CARRY(global V *dst, global const V *totals, uint m, uint base, uint next) {
  uint i = 4 * W + get_global_id(0);
  if (i < m) dst[base + i] += totals[next + i / (4 * W) - 1];
}
#undef V
#undef V4
#undef PREFIX
#undef CARRY
#undef OFFSET
)");

// NOTE: compaction offsets always use unsigned integers even for floating point input
inline constexpr auto __source = __kernel_text(fixed_string(R"(
#if MC_FLOAT
typedef T Prefix;
typedef T4 Prefix4;
#elif MC_BITS == 64
typedef ulong Prefix;
typedef ulong4 Prefix4;
#else
typedef uint Prefix;
typedef uint4 Prefix4;
#endif
#define V Prefix
#define V4 Prefix4
#define PREFIX mc_prefix
#define CARRY mc_prefix_carry
#define OFFSET mc_prefix_offset
)"),
                                               __body, fixed_string(R"(
#define V uint
#define V4 uint4
#define PREFIX mc_counts
#define CARRY mc_counts_carry
#define OFFSET mc_counts_offset
)"),
                                               __body, fixed_string(R"(
inline uint mc_keep(global const T *src, uint i, T x, T value, uint pred) {
  return pred == 6 ? (!i || src[i - 1] != x) : mc_test(x, value, pred);
}

kernel void mc_tally(global const T *src, global uint *totals, uint n, T value, uint pred) {
  uint lane = get_local_id(0), i = 4 * W * get_group_id(0) + lane, sum = 0;
  local uint counts[W];
  for (uint j = 0; j < 4; ++j, i += W) if (i < n) sum += mc_keep(src, i, src[i], value, pred);
  counts[lane] = sum;
  for (uint d = W / 2; d; d >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lane < d) counts[lane] += counts[lane + d];
  }
  if (!lane) totals[get_group_id(0)] = counts[0];
}

kernel void mc_scatter(global const T *src, global T *dst, global uint *totals, uint n, T value, uint pred) {
  uint i = 4 * get_global_id(0), g = get_group_id(0);
  local uint banks[2 * W];
  uint4 keep = (uint4)0;
  T4 x = (T4)0;
  if (i + 4 <= n) x = vload4(0, src + i);
  else for (uint j = 0; j < 4; ++j) if (i + j < n) x[j] = src[i + j];
  for (uint j = 0; j < 4; ++j) if (i + j < n) keep[j] = mc_keep(src, i + j, x[j], value, pred);
  uint sum = keep.s0 + keep.s1 + keep.s2 + keep.s3;
  uint pos = mc_counts_offset(banks, sum) + (g ? totals[g - 1] : 0);
  if (get_num_groups(0) == 1 && get_local_id(0) == W - 1) totals[0] = pos + sum;
  for (uint j = 0; j < 4; ++j) if (keep[j]) dst[pos++] = x[j];
}

kernel void mc_difference(global const Prefix *src, global Prefix *dst, uint n) {
  uint i = get_global_id(0);
  if (i < n) dst[i] = i ? src[i] - src[i - 1] : src[0];
}

// NOTE: preserve only the inputs read across group boundaries before writing in place
kernel void mc_boundaries(global const Prefix *src, global Prefix *prev, uint n) {
  uint g = get_global_id(0), idx = (g + 1) * W;
  if (idx < n) prev[g] = src[idx - 1];
}

kernel void mc_difference_inplace(global Prefix *data, global const Prefix *prev, uint n) {
  uint i = get_global_id(0);
  Prefix value = 0;
  if (i && i < n) value = data[i] - (get_local_id(0) ? data[i - 1] : prev[get_group_id(0) - 1]);
  barrier(CLK_GLOBAL_MEM_FENCE);
  if (i && i < n) data[i] = value;
}
)"));

enum class __mode : u32 { inclusive, exclusive, seeded };

template<usize W>
constexpr u32
__groups(u32 n) noexcept
{
  return (n + 4 * W - 1) / (4 * W);
}

// NOTE: all levels of the prefix tree share one allocation
template<usize W>
constexpr usize
__space(u32 n) noexcept
{
  usize entries = 0;
  while ( n > 4 * W ) {
    n = __groups<W>(n);
    entries += n;
  }
  return entries;
}

template<bool Counts, element T, usize W, class U>
[[nodiscard]] i32
__level(plan<T, W> &p, const cl::buffer &in, const cl::buffer &out, const cl::buffer &totals, u32 n, u32 base, u32 next, U init,
        __mode mode) noexcept
{
  constexpr auto kernel = Counts ? "mc_counts" : "mc_prefix";
  constexpr auto carry = Counts ? "mc_counts_carry" : "mc_prefix_carry";
  const u32 m = n + (mode == __mode::seeded);
  const u32 blocks = __groups<W>(m);
  if ( i32 e = p.template launch<__source>(kernel, blocks * W, in, out, totals, n, base, next, init, static_cast<u32>(mode)) ) return e;
  if ( blocks == 1 ) return 0;
  if ( i32 e = __level<Counts>(p, totals, totals, totals, blocks, next, next + blocks, U{}, __mode::inclusive) ) return e;
  return p.template launch<__source>(carry, m - 4 * W, out, totals, m, base, next);
}

template<__mode Mode, element T, usize W>
[[nodiscard]] i32
__run(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, T init) noexcept
{
  constexpr bool seeded = Mode == __mode::seeded;
  if ( !n ) {
    if constexpr ( seeded ) {
      if ( i32 e = p.check(1, out) ) return e;
      return p.device().fill(out.storage(), init, sizeof(T));
    }
    return 0;
  }
  if ( i32 e = p.check(n, in, out) ) return e;
  if ( seeded && out.size() <= n ) return cl::invalid_value;
  const usize bytes = __space<W>(static_cast<u32>(n) + seeded) * sizeof(T);
  if ( bytes )
    if ( i32 e = p.reserve(bytes) ) return e;
  return __level<false>(p, in.storage(), out.storage(), bytes ? p.scratch() : out.storage(), static_cast<u32>(n), 0, 0, init, Mode);
}

template<element T, usize W>
[[nodiscard]] i32
__compact(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, T value, u32 pred, usize &count) noexcept
{
  if ( !n ) {
    count = 0;
    return 0;
  }
  if ( &in == &out ) return cl::copy_overlap;
  if ( i32 e = p.check(n, in, out) ) return e;
  const u32 length = static_cast<u32>(n), blocks = __groups<W>(length);
  if ( i32 e = p.reserve((blocks + __space<W>(blocks)) * sizeof(u32)) ) return e;
  const auto &totals = p.scratch();
  if ( blocks > 1 ) {
    if ( i32 e = p.template launch<__source>("mc_tally", blocks * W, in.storage(), totals, length, value, pred) ) return e;
    if ( i32 e = __level<true>(p, totals, totals, totals, blocks, 0, blocks, 0u, __mode::inclusive) ) return e;
  }
  if ( i32 e = p.template launch<__source>("mc_scatter", blocks * W, in.storage(), out.storage(), totals, length, value, pred) ) return e;
  u32 result{};
  if ( i32 e = p.device().read(totals, &result, sizeof(result), (blocks - 1) * sizeof(result)) ) return e;
  count = result;
  return 0;
}
}      // namespace __scan

template<element T, usize W>
[[nodiscard]] i32
inclusive_scan(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, __value_t<T> init = {}) noexcept
{
  return __scan::__run<__scan::__mode::inclusive>(p, in, out, n, init);
}

template<element T, usize W>
[[nodiscard]] i32
scan(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n) noexcept
{
  return inclusive_scan(p, in, out, n);
}

template<element T, usize W>
[[nodiscard]] i32
exclusive_scan(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, __value_t<T> init) noexcept
{
  return __scan::__run<__scan::__mode::exclusive>(p, in, out, n, init);
}

template<element T, usize W>
[[nodiscard]] i32
scanl(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, __value_t<T> init) noexcept
{
  return __scan::__run<__scan::__mode::seeded>(p, in, out, n, init);
}

template<element T, usize W>
[[nodiscard]] i32
adjacent_difference(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n) noexcept
{
  if ( !n ) return 0;
  if ( i32 e = p.check(n, in, out) ) return e;
  const u32 length = static_cast<u32>(n);
  if ( &in != &out ) return p.template launch<__scan::__source>("mc_difference", n, in.storage(), out.storage(), length);
  const usize boundaries = (n - 1) / W;
  if ( boundaries ) {
    if ( i32 e = p.reserve(boundaries * sizeof(T)) ) return e;
    if ( i32 e = p.template launch<__scan::__source>("mc_boundaries", boundaries, in.storage(), p.scratch(), length) ) return e;
  }
  return p.template launch<__scan::__source>("mc_difference_inplace", n, out.storage(), boundaries ? p.scratch() : in.storage(), length);
}

template<predicate P, element T, usize W>
[[nodiscard]] i32
filter(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, __value_t<T> value, usize &count) noexcept
{
  return __scan::__compact(p, in, out, n, value, static_cast<u32>(P), count);
}

template<predicate P, element T, usize W>
[[nodiscard]] i32
where(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, __value_t<T> value, usize &count) noexcept
{
  return filter<P>(p, in, out, n, value, count);
}

template<element T, usize W>
[[nodiscard]] i32
unique(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, usize &count) noexcept
{
  return __scan::__compact(p, in, out, n, T{}, 6, count);
}
}      // namespace micron::parallel::gpu
