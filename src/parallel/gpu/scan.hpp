//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "prefix.hpp"

namespace micron::parallel::gpu
{
namespace __scan
{
// NOTE: four consecutive elements per lane and two alternating banks for group prefixes
inline constexpr fixed_string __offset(R"(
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
)");
inline constexpr auto __body = __kernel_text(__offset, fixed_string(R"(
kernel void PREFIX(global const V *src, global V *dst, global const V *totals, uint n,
                   uint base, uint next, V init, uint mode) {
  uint lane = get_local_id(0), m = n + (mode == 2);
  local V banks[2 * W], previous;
  V seed = get_group_id(0) ? totals[next + get_group_id(0) - 1] : init;
  for (uint start = 4 * W * get_group_id(0); start < m; start += 4 * W) {
    uint i = start + 4 * lane;
    V4 x = (V4)0;
    if (i + 4 <= n) x = vload4(0, src + base + i);
    else for (uint j = 0; j < 4; ++j) if (i + j < n) x[j] = src[base + i + j];
    if (!lane) x.s0 += seed;
    x.s1 += x.s0;
    x.s2 += x.s1;
    x.s3 += x.s2;
    V carry = OFFSET(banks, x.s3);
    if (lane == W - 1) previous = carry + x.s3;
    if (mode) x = (V4)(lane ? (V)0 : seed, x.s012);
    if (lane) x += carry;
#if MC_FLOAT
    if (!mode && lane == W - 1 && get_group_id(0) + 1 < get_num_groups(0))
      x.s3 = totals[next + get_group_id(0)];
#endif
    if (i + 4 <= m) vstore4(x, 0, dst + base + i);
    else for (uint j = 0; j < 4; ++j) if (i + j < m) dst[base + i + j] = x[j];
    if (get_num_groups(0) > 1 || start + 4 * W >= m) break;
    barrier(CLK_LOCAL_MEM_FENCE);
    seed = previous;
  }
}

// NOTE: only complete tiles preceding the last tile contribute to subsequent prefixes
kernel void REDUCE(global const V *src, global V *totals, uint base, uint next, V init) {
  uint g = get_group_id(0), lane = get_local_id(0);
#if MC_FLOAT
  // NOTE: keep adjacent values together just as in the final prefix pass
  local V banks[2 * W];
  V4 x = vload4(lane, src + base + 4 * W * g);
  if (!lane && !g) x.s0 += init;
  V sum = ((x.s0 + x.s1) + x.s2) + x.s3;
  V carry = OFFSET(banks, sum);
  if (lane == W - 1) totals[next + g] = carry + sum;
#else
  uint i = base + 4 * W * g + lane;
  local V scratch[W];
  scratch[lane] = src[i] + src[i + W] + src[i + 2 * W] + src[i + 3 * W];
  for (uint d = W / 2; d; d >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lane < d) scratch[lane] += scratch[lane + d];
  }
  if (!lane) totals[next + g] = g ? scratch[0] : scratch[0] + init;
#endif
}

#undef V
#undef V4
#undef PREFIX
#undef REDUCE
#undef OFFSET
)"));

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
#define REDUCE mc_prefix_totals
#define OFFSET mc_prefix_offset
)"),
                                               __body, fixed_string(R"(
#define V uint
#define V4 uint4
#define PREFIX mc_counts
#define REDUCE mc_counts_totals
#define OFFSET mc_counts_offset
)"),
                                               __body, fixed_string(R"(
inline T4 mc_load4(global const T *src, uint i, uint n) {
  if (i + 4 <= n) return vload4(0, src + i);
  T4 x = (T4)0;
  for (uint j = 0; j < 4; ++j) if (i + j < n) x[j] = src[i + j];
  return x;
}

#if MC_FLOAT
#if MC_BITS == 32
typedef uint4 Keys;
#else
typedef ulong4 Keys;
#endif
inline Keys mc_keys(T4 v) {
  return (Keys)(mc_order_key(MC_REPR(v.x)), mc_order_key(MC_REPR(v.y)),
                mc_order_key(MC_REPR(v.z)), mc_order_key(MC_REPR(v.w)));
}
#endif

inline uint4 mc_keep(global const T *src, uint i, T4 x, T value, uint pred, uint n) {
  T4 y = (T4)value;
  if (pred == 6) y = (T4)(i && i < n ? src[i - 1] : (T)0, x.s012);
#if MC_FLOAT
  Keys a = mc_keys(x), b = mc_keys(y);
#else
  T4 a = x, b = y;
#endif
  uint4 keep;
  switch (pred) {
    case 0: keep = convert_uint4(-(a == b)); break;
    case 2: keep = convert_uint4(-(a < b)); break;
    case 3: keep = convert_uint4(-(a <= b)); break;
    case 4: keep = convert_uint4(-(a > b)); break;
    case 5: keep = convert_uint4(-(a >= b)); break;
    default: keep = convert_uint4(-(a != b));
  }
#if MC_FLOAT
  uint4 unordered = convert_uint4((a == MC_NAN_KEY) | (b == MC_NAN_KEY));
  keep = select(keep, (uint4)(pred == 1 || pred == 6), unordered);
#endif
  if (pred == 6 && !i) keep.s0 = 1;
  return keep & convert_uint4(-((i + (uint4)(0, 1, 2, 3)) < n));
}

kernel void mc_tally(global const T *src, global uint *totals, uint n, T value, uint pred) {
  uint lane = get_local_id(0), i = 4 * get_global_id(0);
  local uint counts[W];
  uint4 keep = mc_keep(src, i, mc_load4(src, i, n), value, pred, n);
  uint sum = keep.s0 + keep.s1 + keep.s2 + keep.s3;
  counts[lane] = sum;
  for (uint d = W / 2; d; d >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lane < d) counts[lane] += counts[lane + d];
  }
  if (!lane) totals[get_group_id(0)] = counts[0];
}

kernel void mc_scatter(global const T *src, global T *dst, global uint *totals, uint n, T value, uint pred) {
  uint g = get_group_id(0), lane = get_local_id(0);
  uint base = g ? totals[g - 1] : 0;
  if (get_num_groups(0) > 1) {
    uint count = totals[g] - base;
    if (!count) return;
    if (count == 4 * W) {
      vstore4(vload4(0, src + 4 * get_global_id(0)), 0, dst + base + 4 * lane);
      return;
    }
  }
  local uint banks[2 * W], previous;
  for (uint start = 4 * W * g; start < n; start += 4 * W) {
    uint i = start + 4 * lane;
    T4 x = mc_load4(src, i, n);
    uint4 keep = mc_keep(src, i, x, value, pred, n);
    uint sum = keep.s0 + keep.s1 + keep.s2 + keep.s3;
    uint pos = mc_counts_offset(banks, sum) + base;
    if (get_num_groups(0) == 1 && lane == W - 1) {
      if (start + 4 * W >= n) totals[0] = pos + sum;
      else previous = pos + sum;
    }
    for (uint j = 0; j < 4; ++j) if (keep[j]) dst[pos++] = x[j];
    if (get_num_groups(0) > 1 || start + 4 * W >= n) break;
    barrier(CLK_LOCAL_MEM_FENCE);
    base = previous;
  }
}

// NOTE: a single prefix gives both output positions since rejected counts are complementary
kernel void mc_partition(global const T *src, global T *yes, global T *no, global uint *totals,
                         uint n, T value, uint pred, uint combined) {
  uint g = get_group_id(0), lane = get_local_id(0);
  if (combined) no += totals[get_num_groups(0) - 1];
  uint base = g ? totals[g - 1] : 0;
  if (get_num_groups(0) > 1 && (g + 1) * 4 * W <= n) {
    uint count = totals[g] - base;
    if (!count || count == 4 * W) {
      global T *dst = count ? yes + base : no + (g * 4 * W - base);
      vstore4(vload4(0, src + 4 * get_global_id(0)), lane, dst);
      return;
    }
  }
  local uint banks[2 * W], previous;
  for (uint start = 4 * W * g; start < n; start += 4 * W) {
    uint i = start + 4 * lane;
    T4 x = mc_load4(src, i, n);
    uint4 keep = mc_keep(src, i, x, value, pred, n);
    uint sum = keep.x + keep.y + keep.z + keep.w;
    uint accepted = base + mc_counts_offset(banks, sum);
    uint rejected = i - accepted;
    if (!combined && get_num_groups(0) == 1 && lane == W - 1) {
      if (start + 4 * W >= n) totals[0] = accepted + sum;
      else previous = accepted + sum;
    }
    for (uint j = 0; j < 4 && i + j < n; ++j) {
      if (keep[j]) yes[accepted++] = x[j];
      else no[rejected++] = x[j];
    }
    if (get_num_groups(0) > 1 || start + 4 * W >= n) break;
    barrier(CLK_LOCAL_MEM_FENCE);
    base = previous;
  }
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

template<bool Counts, element T, usize W, class U>
[[nodiscard]] i32
__level(plan<T, W> &p, const cl::buffer &in, const cl::buffer &out, const cl::buffer &totals, u32 n, u32 base, u32 next, U init,
        __mode mode) noexcept
{
  constexpr auto kernel = Counts ? "mc_counts" : "mc_prefix";
  constexpr auto reduce = Counts ? "mc_counts_totals" : "mc_prefix_totals";
  const u32 m = n + (mode == __mode::seeded);
  const u32 blocks = __groups<W>(m);
  if ( blocks > 1 ) {
    const u32 count = blocks - 1;
    if ( i32 e = p.template launch<__source>(reduce, count * W, in, totals, base, next, init) ) return e;
    if ( i32 e = __level<Counts>(p, totals, totals, totals, count, next, next + count, U{}, __mode::inclusive) ) return e;
  }
  return p.template launch<__source>(kernel, blocks * W, in, out, totals, n, base, next, init, static_cast<u32>(mode));
}

template<__mode Mode, element T, usize W>
[[nodiscard]] i32
__run(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, T init) noexcept
{
  constexpr bool seeded = Mode == __mode::seeded;
  if ( !n ) {
    if constexpr ( seeded ) {
      if ( i32 e = p.write(1, out) ) return e;
      return p.device().fill(out.storage(), init, sizeof(T));
    }
    return 0;
  }
  if constexpr ( is_floating_point_v<T> )
    return __scans::run<"a+b", Mode != __mode::inclusive, false, seeded>(p, in, nullptr, out, n, init);
  if ( i32 e = p.read(n, in) ) return e;
  if ( i32 e = p.write(n, out) ) return e;
  if ( seeded && out.size() <= n ) return cl::invalid_value;
  const usize bytes = __space<W>(static_cast<u32>(n) + seeded) * sizeof(T);
  if ( bytes )
    if ( i32 e = p.reserve(bytes) ) return e;
  return __level<false>(p, in.storage(), out.storage(), bytes ? p.scratch() : out.storage(), static_cast<u32>(n), 0, 0, init, Mode);
}

template<element T, usize W>
[[nodiscard]] i32
__tally(plan<T, W> &p, const buffer<T> &in, u32 length, T value, u32 pred, u32 blocks) noexcept
{
  if ( i32 e = p.reserve((blocks + __space<W>(blocks)) * sizeof(u32)) ) return e;
  const auto &totals = p.scratch();
  if ( blocks > 1 ) {
    if ( i32 e = p.template launch<__source>("mc_tally", blocks * W, in.storage(), totals, length, value, pred) ) return e;
    if ( i32 e = __level<true>(p, totals, totals, totals, blocks, 0, blocks, 0u, __mode::inclusive) ) return e;
  }
  return 0;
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
  if ( i32 e = p.read(n, in) ) return e;
  if ( i32 e = p.write(n, out) ) return e;
  const u32 length = static_cast<u32>(n), blocks = __groups<W>(length);
  if ( i32 e = __tally(p, in, length, value, pred, blocks) ) return e;
  const auto &totals = p.scratch();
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
  if ( i32 e = p.read(n, in) ) return e;
  if ( i32 e = p.write(n, out) ) return e;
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
