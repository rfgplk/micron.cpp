//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "order.hpp"

namespace micron::parallel::gpu
{
namespace __permutation
{
template<class R>
concept result = is_same_v<R, bool> || is_same_v<R, buffer<u32>>;

inline constexpr auto source = __kernel_text(__order::keys, fixed_string(R"(
inline int precedes(K a, K b, uint prev) {
  return prev ? order(a) > order(b) : order(a) < order(b);
}

kernel void mc_pivots(global const K *x, uint n, uint prev, global uint *blocks) {
  uint g = get_group_id(0), lane = get_local_id(0);
  uint i = 4 * get_global_id(0) + 1, best = 0;
  local uint pivot;
  if (!lane) pivot = 0;
  barrier(CLK_LOCAL_MEM_FENCE);
  // NOTE: the final four elements can straddle two groups
  if (g + 2 >= get_num_groups(0) || !precedes(x[n - 4], x[n - 1], prev)) {
    for (uint j = i; j < min(i + 4, n); ++j)
      if (precedes(x[j - 1], x[j], prev)) best = j;
  }
  if (best) atomic_max(&pivot, best);
  barrier(CLK_LOCAL_MEM_FENCE);
  if (!lane) blocks[g] = pivot;
}

inline void reverse_suffix(global K *x, uint start, uint n) {
  for (uint i = get_global_id(0); i < (n - start) / 2; i += get_global_size(0)) {
    K v = x[start + i];
    x[start + i] = x[n - 1 - i];
    x[n - 1 - i] = v;
  }
}

kernel void mc_suffix(global K *x, uint n, global const uint *start) {
  reverse_suffix(x, *start, n);
}

// NOTE: probe from the end so a short suffix takes just one round
kernel void mc_permute(global K *x, uint n, uint prev, global uint *advanced, global uint *blocks, uint count) {
  uint lane = get_local_id(0);
  local uint pivot;
  if (!lane) pivot = 0;
  barrier(CLK_LOCAL_MEM_FENCE);
  for (uint end = count ? count : n - 1; ; end -= W) {
    if (lane < end) {
      uint i = end - lane;
      if (count) {
        uint candidate = blocks[i - 1];
        if (candidate) atomic_max(&pivot, candidate);
      } else if (precedes(x[i - 1], x[i], prev)) atomic_max(&pivot, i);
    }
    barrier(CLK_LOCAL_MEM_FENCE | CLK_GLOBAL_MEM_FENCE);
    if (pivot || end <= W) break;
    barrier(CLK_LOCAL_MEM_FENCE);
  }
  uint start = pivot;
  if (!lane) {
    *advanced = start != 0;
    if (start) {
      K v = x[start - 1];
      uint lo = start, hi = n;
      while (lo + 1 < hi) {
        uint mid = (lo + hi) >> 1;
        if (precedes(v, x[mid], prev)) lo = mid;
        else hi = mid;
      }
      x[start - 1] = x[lo];
      x[lo] = v;
    }
  }
  if (count) {
    if (!lane) blocks[0] = start;
    return;
  }
  barrier(CLK_GLOBAL_MEM_FENCE);
  reverse_suffix(x, start, n);
}
)"));

template<bool Previous, element T, usize W, result R>
[[nodiscard]] i32
run(plan<T, W> &p, buffer<T> &values, usize n, R &advanced) noexcept
{
  if ( i32 e = p.update(n, values) ) return e;
  auto launch = [&](const cl::buffer &out) {
    const u32 groups = n > 32 * W ? (n - 1 + 4 * W - 1) / (4 * W) : 0;
    const auto &blocks = groups ? p.scratch() : out;
    if ( groups ) {
      if ( i32 e = p.reserve(groups * sizeof(u32)) ) return e;
      if ( i32 e = p.template launch<source>("mc_pivots", groups * W, values.storage(), u32(n), u32(Previous), blocks) ) return e;
    }
    if ( i32 e = p.template launch<source>("mc_permute", W, values.storage(), u32(n), u32(Previous), out, blocks, groups) ) return e;
    if ( !groups ) return 0;
    return p.template launch<source>("mc_suffix", n / 2, values.storage(), u32(n), blocks);
  };
  if constexpr ( is_same_v<R, buffer<u32>> ) {
    if ( i32 e = p.write(1, advanced) ) return e;
    if constexpr ( is_same_v<T, u32> )
      if ( &values == &advanced ) return cl::copy_overlap;
    if ( n < 2 ) return __order::constant(p, advanced, 0);
    return launch(advanced.storage());
  } else {
    u32 value{};
    if ( n >= 2 ) {
      if ( i32 e = p.reserve(0, sizeof(u32)) ) return e;
      if ( i32 e = launch(p.scratch(true)) ) return e;
      if ( i32 e = p.device().read(p.scratch(true), &value, sizeof(u32)) ) return e;
    }
    advanced = value != 0;
    return 0;
  }
}
}      // namespace __permutation

template<element T, usize W, __permutation::result R>
[[nodiscard]] i32
next_permutation(plan<T, W> &p, buffer<T> &values, usize n, R &advanced) noexcept
{
  return __permutation::run<false>(p, values, n, advanced);
}

template<element T, usize W, __permutation::result R>
[[nodiscard]] i32
prev_permutation(plan<T, W> &p, buffer<T> &values, usize n, R &advanced) noexcept
{
  return __permutation::run<true>(p, values, n, advanced);
}
}      // namespace micron::parallel::gpu
