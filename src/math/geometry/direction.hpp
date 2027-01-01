//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../__precision.hpp"
#include "../ieee.hpp"
#include "../mk.hpp"
#include "../quants/vec.hpp"
#include "../sqrt.hpp"

#if defined(__micron_fast_math)
__micron_math_precise_begin
#endif
    namespace micron::math::geometry::detail
{

  // Work in units of the largest component. Dividing each component directly
  // also handles vectors whose reciprocal scale would overflow.
  template<ieee754_floating F, usize N> constexpr F rescale(vec<F, N> & v) noexcept
  {
    F scale = F(0);
    for ( usize i = 0; i < N; ++i ) {
      const F magnitude = v.data[i] < F(0) ? -v.data[i] : v.data[i];
      if ( magnitude > scale ) scale = magnitude;
    }
    if ( scale > F(0) && scale != F(1) )
      for ( usize i = 0; i < N; ++i ) v.data[i] /= scale;
    return scale;
  }

  // A finite pair of endpoints can have an unrepresentable separation.
  // Halve both endpoints only in that case, before scaling the direction.
  template<ieee754_floating F, usize N> constexpr vec<F, N> edge_direction(const vec<F, N> &start, const vec<F, N> &end) noexcept
  {
    vec<F, N> v{};
    bool overflow = false;
    for ( usize i = 0; i < N; ++i ) {
      v.data[i] = end.data[i] - start.data[i];
      overflow |= !ieee::is_finite(v.data[i]);
    }
    if ( overflow )
      for ( usize i = 0; i < N; ++i ) v.data[i] = end.data[i] * F(0.5) - start.data[i] * F(0.5);
    rescale(v);
    return v;
  }

  template<ieee754_floating F, usize N> constexpr F scaled_length(const vec<F, N> &v) noexcept
  {
    F sum = F(0);
    for ( usize i = 0; i < N; ++i ) sum += v.data[i] * v.data[i];
    return math::fsqrt(sum);
  }

  template<ieee754_floating F, usize N> constexpr vec<F, N> unit_direction(const vec<F, N> &direction, F *offset = nullptr) noexcept
  {
    auto v = direction;
    const auto scale = rescale(v);
    if ( scale == F(0) ) return v;
    const auto length = scaled_length(v);
    for ( usize i = 0; i < N; ++i ) v.data[i] /= length;
    if ( offset ) {
      const F scaled = *offset / scale;
      *offset = ieee::is_finite(scaled) ? scaled / length : (*offset / length) / scale;
    }
    return v;
  }

  // Compensate for rounding of the second product before normalizing.
  // With a single FMA even equal vectors can give a nonzero residual which
  // normalization would turn into a spurious unit normal.
  template<ieee754_floating F> constexpr vec<F, 3> unit_cross(const vec<F, 3> &a, const vec<F, 3> &b) noexcept
  {
    const auto component = [&](usize i, usize j) {
      const F rounded = a.data[j] * b.data[i];
      const F correction = math::fma(-a.data[j], b.data[i], rounded);
      return math::fma(a.data[i], b.data[j], -rounded) + correction;
    };
    return unit_direction(vec<F, 3>{ component(1, 2), component(2, 0), component(0, 1) });
  }

}      // namespace micron::math::geometry::detail

#if defined(__micron_fast_math)
__micron_math_precise_end
#endif
