//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../algorithm/gpu/workspace.hpp"
#include "../matrix/gpu/view.hpp"

namespace micron::math::compute::gpu
{
using cl::device;
using cl::event;
using matrix::gpu::real;
using matrix::gpu::view;
using micron::gpu::workspace;
using parallel::gpu::__value_t;
using parallel::gpu::element;
using parallel::gpu::max_count;
using parallel::gpu::plan;

// NOTE: storage types may be narrower than the computation type
template<parallel::device_element T> using buffer = parallel::device_buffer<cl::device, T>;

// NOTE: strides are in elements and batches must not overlap
template<parallel::device_element T> struct batch_view {
  using value_type = T;
  buffer<T> &data;
  usize count, rows, cols, ld, stride;

  constexpr batch_view(buffer<T> &b, usize batches, usize r, usize c, usize pitch = 0, usize step = 0) noexcept
      : data(b), count(batches), rows(r), cols(c), ld(pitch ? pitch : c), stride(step)
  {
    if ( !stride ) stride = ld && rows > max_count / ld ? max_count + 1 : rows * ld;
  }

  [[nodiscard]] constexpr bool
  valid() const noexcept
  {
    if ( count > max_count || rows > max_count || cols > ld || ld > max_count || stride > max_count ) return false;
    if ( !count || !rows || !cols ) return true;
    if ( rows - 1 > (max_count - cols) / ld ) return false;
    const usize span = (rows - 1) * ld + cols;
    return stride >= span && count - 1 <= (max_count - span) / stride;
  }

  [[nodiscard]] constexpr usize
  size() const noexcept
  {
    return count && rows && cols ? (count - 1) * stride + (rows - 1) * ld + cols : 0;
  }

  template<element U, usize W>
  [[nodiscard]] i32
  check(const plan<U, W> &p) const noexcept
  {
    if ( !valid() ) return cl::invalid_value;
    return p.check(size(), data);
  }

  template<element U, usize W>
  [[nodiscard]] i32
  read(const plan<U, W> &p) const noexcept
  {
    if ( !valid() ) return cl::invalid_value;
    return p.read(size(), data);
  }

  template<element U, usize W>
  [[nodiscard]] i32
  write(const plan<U, W> &p) const noexcept
  {
    if ( !valid() ) return cl::invalid_value;
    return p.write(size(), data);
  }

  template<element U, usize W>
  [[nodiscard]] i32
  update(const plan<U, W> &p) const noexcept
  {
    if ( !valid() ) return cl::invalid_value;
    return p.update(size(), data);
  }
};
}      // namespace micron::math::compute::gpu
