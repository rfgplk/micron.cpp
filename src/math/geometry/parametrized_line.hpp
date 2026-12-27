//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../ieee.hpp"
#include "../linalg/ops.hpp"
#include "../quants/vec.hpp"
#include "../sqrt.hpp"
#include "hyperplane.hpp"

#if defined(__micron_fast_math)
__micron_math_precise_begin
#endif
    namespace micron
{
  namespace math
  {
  namespace geometry
  {

  // L(t) = origin + t * direction
  template<ieee754_floating F, usize Dim>
    requires(Dim >= 2 && Dim <= 16)
  struct parametrized_line {
    vec<F, Dim> origin;
    vec<F, Dim> direction;

    [[nodiscard, gnu::always_inline]] constexpr vec<F, Dim>
    point_at(F t) const noexcept
    {
      vec<F, Dim> r{};
      for ( usize i = 0; i < Dim; ++i ) r.data[i] = origin.data[i] + t * direction.data[i];
      return r;
    }

    // perpendicular distance from p to the line
    [[nodiscard]] constexpr F
    distance(const vec<F, Dim> &p) const noexcept
    {
      [[maybe_unused]] const math::__impl::gradual_underflow fp{};
      auto d = direction;
      detail::rescale(d);
      vec<F, Dim> delta{};
      F dot = F(0), squared = F(0);
      for ( usize i = 0; i < Dim; ++i ) {
        delta.data[i] = p.data[i] - origin.data[i];
        dot += delta.data[i] * d.data[i];
        squared += d.data[i] * d.data[i];
      }
      // Opposite endpoints can overflow even along a coordinate that
      // disappears completely in the perpendicular projection.
      F units = F(1);
      if ( !ieee::is_finite(dot) ) {
        units = F(2 * Dim);
        dot = F(0);
        for ( usize i = 0; i < Dim; ++i ) {
          delta.data[i] = p.data[i] / units - origin.data[i] / units;
          dot += delta.data[i] * d.data[i];
        }
      }
      const F t = squared > F(0) ? dot / squared : F(0);
      for ( usize i = 0; i < Dim; ++i ) delta.data[i] -= t * d.data[i];
      const F scale = detail::rescale(delta);
      return units * (scale * detail::scaled_length(delta));
    }

    [[nodiscard]] constexpr bool
    parallel(const hyperplane<F, Dim> &h) const noexcept
    {
      [[maybe_unused]] const math::__impl::gradual_underflow fp{};
      auto d = direction;
      detail::rescale(d);
      return linalg::ops::dot(h.normal, d) == F(0);
    }

    // t such that L(t) is on the hyperplane, 0 if parallel
    [[nodiscard]] constexpr F
    intersection_param(const hyperplane<F, Dim> &h) const noexcept
    {
      [[maybe_unused]] const math::__impl::gradual_underflow fp{};
      auto d = direction;
      const auto scale = detail::rescale(d);
      const auto denominator = linalg::ops::dot(h.normal, d);
      if ( denominator == F(0) ) return F(0);
      const auto numerator = -h.signed_distance(origin);
      const auto scaled = numerator / denominator;
      return ieee::is_finite(scaled) ? scaled / scale : (numerator / scale) / denominator;
    }

    [[nodiscard]] constexpr vec<F, Dim>
    intersection_point(const hyperplane<F, Dim> &h) const noexcept
    {
      [[maybe_unused]] const math::__impl::gradual_underflow fp{};
      // The position may be representable even when the parameter overflows.
      auto line = *this;
      detail::rescale(line.direction);
      return line.point_at(line.intersection_param(h));
    }
  };

  };      // namespace geometry
  };      // namespace math
};      // namespace micron
#if defined(__micron_fast_math)
__micron_math_precise_end
#endif
