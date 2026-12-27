//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../parallel/gpu/engine.hpp"

namespace micron::math::matrix::gpu
{
using micron::parallel::gpu::__value_t;
using micron::parallel::gpu::buffer;
using micron::parallel::gpu::max_count;
using micron::parallel::gpu::plan;

template<class T>
concept real = micron::parallel::gpu::element<T> && is_floating_point_v<T>;

// NOTE: nonowning row major view with stride in elements
template<real T> struct view {
  using value_type = T;

  buffer<T> &data;
  usize rows, cols, ld;

  constexpr view(buffer<T> &b, usize r, usize c, usize stride = 0) noexcept : data(b), rows(r), cols(c), ld(stride ? stride : c) { }

  [[nodiscard]] constexpr bool
  valid() const noexcept
  {
    return rows <= max_count && cols <= ld && ld <= max_count && (!cols || !rows || rows - 1 <= (max_count - cols) / ld);
  }

  [[nodiscard]] constexpr usize
  size() const noexcept
  {
    return rows && cols ? (rows - 1) * ld + cols : 0;
  }

  template<usize W>
  [[nodiscard]] i32
  check(const plan<T, W> &p) const noexcept
  {
    if ( !valid() ) return cl::invalid_value;
    return p.check(size(), data);
  }
};
}      // namespace micron::math::matrix::gpu
