//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "scan.hpp"

namespace micron::parallel::gpu
{
// NOTE: op is an associative opencl c expression in a and b and init seeds each segment once
template<fixed_string Op, element T, usize W>
[[nodiscard]] i32
inclusive_scan(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, __value_t<T> init) noexcept
{
  if constexpr ( __reduce::is_sum<Op> )
    return inclusive_scan(p, in, out, n, init);
  else
    return __scans::run<Op, false, false>(p, in, nullptr, out, n, init);
}

template<fixed_string Op, element T, usize W>
[[nodiscard]] i32
exclusive_scan(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, __value_t<T> init) noexcept
{
  if constexpr ( __reduce::is_sum<Op> )
    return exclusive_scan(p, in, out, n, init);
  else
    return __scans::run<Op, true, false>(p, in, nullptr, out, n, init);
}

// NOTE: index zero and nonzero head flags start new segments
template<fixed_string Op = "a+b", element T, usize W>
[[nodiscard]] i32
segmented_inclusive_scan(plan<T, W> &p, const buffer<T> &in, const buffer<u32> &heads, buffer<T> &out, usize n,
                         __value_t<T> init = {}) noexcept
{
  return __scans::run<Op, false, true>(p, in, &heads, out, n, init);
}

template<fixed_string Op = "a+b", element T, usize W>
[[nodiscard]] i32
segmented_exclusive_scan(plan<T, W> &p, const buffer<T> &in, const buffer<u32> &heads, buffer<T> &out, usize n,
                         __value_t<T> init = {}) noexcept
{
  return __scans::run<Op, true, true>(p, in, &heads, out, n, init);
}

template<binary_op Op, element T, usize W>
  requires __reduce::supported<Op, T>
[[nodiscard]] i32
inclusive_scan(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, __value_t<T> init) noexcept
{
  return inclusive_scan<__reduce::expression<Op>>(p, in, out, n, init);
}

template<binary_op Op, element T, usize W>
  requires __reduce::supported<Op, T>
[[nodiscard]] i32
exclusive_scan(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, __value_t<T> init) noexcept
{
  return exclusive_scan<__reduce::expression<Op>>(p, in, out, n, init);
}

template<binary_op Op, element T, usize W>
  requires __reduce::supported<Op, T>
[[nodiscard]] i32
segmented_inclusive_scan(plan<T, W> &p, const buffer<T> &in, const buffer<u32> &heads, buffer<T> &out, usize n,
                         __value_t<T> init = {}) noexcept
{
  return segmented_inclusive_scan<__reduce::expression<Op>>(p, in, heads, out, n, init);
}

template<binary_op Op, element T, usize W>
  requires __reduce::supported<Op, T>
[[nodiscard]] i32
segmented_exclusive_scan(plan<T, W> &p, const buffer<T> &in, const buffer<u32> &heads, buffer<T> &out, usize n,
                         __value_t<T> init = {}) noexcept
{
  return segmented_exclusive_scan<__reduce::expression<Op>>(p, in, heads, out, n, init);
}

}      // namespace micron::parallel::gpu
