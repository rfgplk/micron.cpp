//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// hyperplanes

#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../ieee.hpp"
#include "../linalg/ops.hpp"
#include "../quants/vec.hpp"
#include "direction.hpp"

#if defined(__micron_fast_math)
__micron_math_precise_begin
#endif
    namespace micron
{
  namespace math
  {
  namespace geometry
  {

  template<ieee754_floating F, usize Dim>
    requires(Dim >= 2 && Dim <= 16)
  struct hyperplane {
    vec<F, Dim> normal;
    F offset;

    // Normalize both sides of the plane equation. A zero normal stays zero.
    [[nodiscard]] constexpr hyperplane
    normalized() const noexcept
    {
      [[maybe_unused]] const math::__impl::gradual_underflow fp{};
      auto result = *this;
      result.normal = detail::unit_direction(normal, &result.offset);
      return result;
    }

    // plane through point p with unit normal n
    [[nodiscard]] static constexpr hyperplane
    through(const vec<F, Dim> &p, const vec<F, Dim> &n) noexcept
    {
      hyperplane r{ n, F(0) };
      F off = F(0);
      for ( usize i = 0; i < Dim; ++i ) off -= n.data[i] * p.data[i];
      r.offset = off;
      return r;
    }

    // 3D plane through three points
    [[nodiscard]] static constexpr hyperplane
    through3(const vec<F, 3> &a, const vec<F, 3> &b, const vec<F, 3> &c) noexcept
      requires(Dim == 3)
    {
      [[maybe_unused]] const math::__impl::gradual_underflow fp{};
      return through(a, detail::unit_cross(detail::edge_direction(a, b), detail::edge_direction(a, c)));
    }

    [[nodiscard, gnu::always_inline]] constexpr F
    signed_distance(const vec<F, Dim> &p) const noexcept
    {
      F s = offset;
      for ( usize i = 0; i < Dim; ++i ) s += normal.data[i] * p.data[i];
      return s;
    }

    [[nodiscard, gnu::always_inline]] constexpr vec<F, Dim>
    projection(const vec<F, Dim> &p) const noexcept
    {
      F d = signed_distance(p);
      vec<F, Dim> r{};
      for ( usize i = 0; i < Dim; ++i ) r.data[i] = p.data[i] - d * normal.data[i];
      return r;
    }
  };

  };      // namespace geometry
  };      // namespace math
};      // namespace micron
#if defined(__micron_fast_math)
__micron_math_precise_end
#endif
