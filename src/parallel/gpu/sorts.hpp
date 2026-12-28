//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "scan.hpp"
#include "sort.hpp"

namespace micron::parallel::gpu
{
namespace __sorts
{
inline constexpr fixed_string types(R"(
#if MC_BITS == 32
typedef uint U;
typedef int2 SignedPair;
typedef uint2 UnsignedPair;
#else
typedef ulong U;
typedef long2 SignedPair;
typedef ulong2 UnsignedPair;
#endif
#if MC_SIGNED
typedef SignedPair Pair;
#else
typedef UnsignedPair Pair;
#endif
)");

// NOTE: keep the largest histogram below the count limit even for two lane plans
template<usize W> inline constexpr usize tile_size = W < 8 ? 32 : 4 * W;

template<fixed_string Key> inline constexpr bool identity = Key.size() == 1 && Key[0] == 'x';

template<fixed_string Key>
inline constexpr auto projection = [] {
  if constexpr ( identity<Key> )
    return fixed_string(R"(
inline U project(T x) {
#if MC_SIGNED
  return (U)x ^ ((U)1 << (MC_BITS - 1));
#else
  return x;
#endif
}
)");
  else {
    // NOTE: all ones tests the promoted sign at compile time before widening to 64 bits
    return __kernel_text(fixed_string("inline ulong project(T x) {\n  return (ulong)("), Key, fixed_string(") ^ ((("), Key,
                         fixed_string(") | ~("), Key, fixed_string(")) < 0 ? 1UL << 63 : 0UL);\n}\n"));
  }
}();

template<fixed_string Key, bool Paired>
inline constexpr auto source
    = __kernel_text(types, fixed_string(Paired ? "#define PAIRED 1\n" : "#define PAIRED 0\n"), projection<Key>, fixed_string(R"(
#define ITEMS (W < 8 ? 32 / W : 4)
#define TILE (ITEMS * W)
#define BINS 16
#define WORDS ((TILE + 31) / 32)
inline uint digit(T x, uint shift) {
  return (uint)(project(x) >> shift) & (BINS - 1);
}

// NOTE: digit major layout lets one exclusive scan supply offsets for every group and bucket
kernel void mc_histogram(global const T *src, global uint *hist, uint n, uint shift) {
  local uint bins[BINS];
  uint lane = get_local_id(0), g = get_group_id(0);
  for (uint j = lane; j < BINS; j += W) bins[j] = 0;
  barrier(CLK_LOCAL_MEM_FENCE);
  for (uint j = 0; j < ITEMS; ++j) {
    uint i = g * TILE + j * W + lane;
    if (i < n) atomic_inc(bins + digit(src[i], shift));
  }
  barrier(CLK_LOCAL_MEM_FENCE);
  for (uint j = lane; j < BINS; j += W) hist[j * get_num_groups(0) + g] = bins[j];
}

// NOTE: one bit per position makes each bucket rank independent of lane execution order
kernel void mc_radix(global const T *src, global T *dst, global const uint *hist, uint n, uint shift,
                     global const uint *payload, global uint *sorted, uint alternate) {
  local uint masks[BINS * WORDS], base[BINS * WORDS];
  uint lane = get_local_id(0), g = get_group_id(0), i = ITEMS * get_global_id(0);
  uint valid = i < n ? min(n - i, (uint)ITEMS) : 0;
  uint key = digit(src[g * TILE], shift);
  uint off = key * get_num_groups(0) + g;
  uint start = hist[off], end = off + 1 == get_num_groups(0) * BINS ? n : hist[off + 1];
#if PAIRED
  if (alternate) payload = (global const uint *)(src + n);
  else sorted = (global uint *)(dst + n);
#endif
  // NOTE: a single digit tile has the input order already
  if (end - start == TILE) {
    for (uint j = 0; j < ITEMS; j += 4) {
      vstore4(vload4(0, src + i + j), 0, dst + start + lane * ITEMS + j);
#if PAIRED
      vstore4(vload4(0, payload + i + j), 0, sorted + start + lane * ITEMS + j);
#endif
    }
    return;
  }
  T keys[ITEMS];
  if (valid == ITEMS) {
    for (uint j = 0; j < ITEMS; j += 4) vstore4(vload4(0, src + i + j), 0, keys + j);
  } else for (uint j = 0; j < valid; ++j) keys[j] = src[i + j];
  for (uint j = lane; j < BINS * WORDS; j += W) masks[j] = 0;
  barrier(CLK_LOCAL_MEM_FENCE);
  uint word = (ITEMS * lane) >> 5, bit = 1u << ((ITEMS * lane) & 31);
  uint bucket[ITEMS];
  for (uint j = 0; j < ITEMS; ++j) if (j < valid) {
    bucket[j] = digit(keys[j], shift);
    atomic_or(masks + bucket[j] * WORDS + word, bit << j);
  }
  barrier(CLK_LOCAL_MEM_FENCE);
  for (uint b = lane; b < BINS; b += W) {
    uint pos = hist[b * get_num_groups(0) + g];
    for (uint k = 0; k < WORDS; ++k) {
      base[b * WORDS + k] = pos;
      pos += popcount(masks[b * WORDS + k]);
    }
  }
  barrier(CLK_LOCAL_MEM_FENCE);
  for (uint j = 0; j < ITEMS; ++j) if (j < valid) {
    uint b = bucket[j];
    uint rank = popcount(masks[b * WORDS + word] & ((bit << j) - 1));
    uint at = base[b * WORDS + word] + rank;
    dst[at] = keys[j];
#if PAIRED
    sorted[at] = payload[i + j];
#endif
  }
}
)"));

template<fixed_string Key, bool Paired, element T, usize W>
[[nodiscard]] i32
run(plan<T, W> &p, buffer<T> &values, buffer<u32> *payload, usize n) noexcept
{
  if ( !n ) return 0;
  if ( i32 e = p.update(n, values) ) return e;
  if constexpr ( Paired ) {
    if ( i32 e = p.update(n, *payload) ) return e;
    if constexpr ( is_same_v<T, u32> )
      if ( &values == payload ) return cl::copy_overlap;
  }
  if ( n == 1 ) return 0;
  constexpr usize tile = tile_size<W>, width = sizeof(T) + (Paired ? sizeof(u32) : 0);
  const usize groups = (n + tile - 1) / tile;
  if ( n > ~usize{} / width ) return cl::invalid_value;
  const u32 length = static_cast<u32>(n), bins = static_cast<u32>(groups * 16);
  const usize entries = bins + __scan::__space<W>(bins);
  if ( entries > ~usize{} / sizeof(u32) ) return cl::invalid_value;
  if ( i32 e = p.reserve(n * width, entries * sizeof(u32)) ) return e;
  const auto &hist = p.scratch(true), &data = values.storage(), &extra = p.scratch();
  const auto &tags = Paired ? payload->storage() : data;
  constexpr u32 bits = identity<Key> ? 8 * sizeof(T) : 64;
  for ( u32 shift = 0; shift < bits; shift += 4 ) {
    const u32 alternate = (shift >> 2) & 1;
    const auto &src = alternate ? extra : data, &dst = alternate ? data : extra;
    if ( i32 e = p.template launch<source<Key, Paired>>("mc_histogram", groups * W, src, hist, length, shift) ) return e;
    if ( i32 e = __scan::__level<true>(p, hist, hist, hist, bins, 0, bins, 0u, __scan::__mode::exclusive) ) return e;
    if ( i32 e = p.template launch<source<Key, Paired>>("mc_radix", groups * W, src, dst, hist, length, shift, tags, tags, alternate) )
      return e;
  }
  return 0;
}

inline constexpr auto dense = __kernel_text(types, fixed_string(R"(
kernel void mc_span(global const T *data, global const Pair *partial, global Pair *out, uint n, uint pass) {
  uint lane = get_local_id(0);
  Pair span = (Pair)(MC_MAX, MC_MIN);
  for (uint i = get_global_id(0); i < n; i += get_global_size(0)) {
    Pair v = pass ? partial[i] : (Pair)data[i];
    span = (Pair)(min(span.x, v.x), max(span.y, v.y));
  }
  local Pair tile[W];
  tile[lane] = span;
  for (uint d = W / 2; d; d >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lane < d) {
      Pair v = tile[lane + d];
      span = (Pair)(min(span.x, v.x), max(span.y, v.y));
      tile[lane] = span;
    }
  }
  if (!lane) out[get_group_id(0)] = span;
}

kernel void mc_count_bins(global const T *data, global uint *counts, uint n, T low, uint bins) {
  local uint block[256];
  uint lane = get_local_id(0);
  if (bins <= 256) {
    for (uint k = lane; k < bins; k += W) block[k] = 0;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint i = get_global_id(0); i < n; i += get_global_size(0))
      atomic_inc(block + (uint)((U)data[i] - (U)low));
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint k = lane; k < bins; k += W) if (block[k]) atomic_add(counts + k, block[k]);
  } else {
    for (uint i = get_global_id(0); i < n; i += get_global_size(0))
      atomic_inc(counts + (uint)((U)data[i] - (U)low));
  }
}

kernel void mc_expand(global T *data, global const uint *counts, uint n, T low, uint bins) {
  uint i = 4 * get_global_id(0);
  if (i >= n) return;
  uint lo = 0, hi = bins;
  while (lo < hi) {
    uint mid = (lo + hi) >> 1;
    if (counts[mid] <= i) lo = mid + 1;
    else hi = mid;
  }
  T4 v = (T4)(low + (T)lo);
  if (counts[lo] < i + 4)
    for (uint j = 1; j < 4 && i + j < n; ++j) {
      if (counts[lo] <= i + j) {
        ++lo;
        if (counts[lo] <= i + j) {
          hi = bins;
          while (lo < hi) {
            uint mid = (lo + hi) >> 1;
            if (counts[mid] <= i + j) lo = mid + 1;
            else hi = mid;
          }
        }
      }
      v[j] = low + (T)lo;
    }
  if (i + 4 <= n) vstore4(v, 0, data + i);
  else for (uint j = 0; i + j < n; ++j) data[i + j] = v[j];
}
)"));
}      // namespace __sorts

// NOTE: key is a pure opencl integer expression in x and equal keys keep their original order
template<fixed_string Key = "x", element T, usize W>
  requires is_integral_v<T>
[[nodiscard]] i32
radix(plan<T, W> &p, buffer<T> &values, usize n) noexcept
{
  if constexpr ( __sorts::identity<Key> )
    if ( n <= 4 * W ) return sort(p, values, n);
  return __sorts::run<Key, false>(p, values, nullptr, n);
}

template<fixed_string Key = "x", element T, usize W>
  requires is_integral_v<T>
[[nodiscard]] i32
radix_by_key(plan<T, W> &p, buffer<T> &keys, buffer<u32> &payload, usize n) noexcept
{
  return __sorts::run<Key, true>(p, keys, &payload, n);
}

// NOTE: read one pair of extrema before choosing the histogram size or sparse fallback
template<element T, usize W>
  requires is_integral_v<T>
[[nodiscard]] i32
counting(plan<T, W> &p, buffer<T> &values, usize n) noexcept
{
  if ( n <= 4 * W ) return sort(p, values, n);
  if ( i32 e = p.update(n, values) ) return e;
  constexpr usize stride = 2 * sizeof(T);
  const usize blocks = (n + 4 * W - 1) / (4 * W), groups = blocks < 512 ? blocks : 512;
  if ( i32 e = p.reserve(groups * stride, stride) ) return e;
  const auto &data = values.storage();
  const u32 length = static_cast<u32>(n);
  if ( i32 e = p.template launch<__sorts::dense>("mc_span", groups * W, data, p.scratch(), p.scratch(), length, 0u) ) return e;
  if ( i32 e = p.template launch<__sorts::dense>("mc_span", W, data, p.scratch(), p.scratch(true), static_cast<u32>(groups), 1u) ) return e;
  T ends[2]{};
  if ( i32 e = p.device().read(p.scratch(true), ends, stride) ) return e;
  using U = make_unsigned_t<T>;
  const U span = static_cast<U>(ends[1]) - static_cast<U>(ends[0]);
  if ( !span ) return 0;
  if ( span >= 65536 || span > 4ull * n ) return radix(p, values, n);
  const u32 bins = static_cast<u32>(span + 1);
  if ( i32 e = p.reserve((bins + __scan::__space<W>(bins)) * sizeof(u32)) ) return e;
  const auto &counts = p.scratch();
  if ( i32 e = p.device().fill(counts, 0u, bins * sizeof(u32)) ) return e;
  if ( i32 e = p.template launch<__sorts::dense>("mc_count_bins", groups * W, data, counts, length, ends[0], bins) ) return e;
  if ( i32 e = __scan::__level<true>(p, counts, counts, counts, bins, 0, bins, 0u, __scan::__mode::inclusive) ) return e;
  return p.template launch<__sorts::dense>("mc_expand", (n + 3) / 4, data, counts, length, ends[0], bins);
}
}      // namespace micron::parallel::gpu
