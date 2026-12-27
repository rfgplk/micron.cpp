//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../__precision.hpp"
#include "../bits/manip.hpp"
#include "../ieee.hpp"
#include "../quants/vec.hpp"

#if defined(__micron_fast_math)
__micron_math_precise_begin
#endif
    namespace micron
{
  namespace math
  {
  namespace geometry
  {

  // axis-aligned bounding box
  template<ieee754_floating F, usize Dim>
    requires(Dim >= 2 && Dim <= 16)
  struct aligned_box {
    vec<F, Dim> min_corner;
    vec<F, Dim> max_corner;

    [[nodiscard]] static constexpr aligned_box
    empty() noexcept
    {
      aligned_box r{};
      // empty box
      for ( usize i = 0; i < Dim; ++i ) {
        r.min_corner.data[i] = F(1);
        r.max_corner.data[i] = F(-1);
      }
      return r;
    }

    [[nodiscard, gnu::always_inline]] constexpr bool
    is_empty() const noexcept
    {
      for ( usize i = 0; i < Dim; ++i )
        if ( min_corner.data[i] > max_corner.data[i] ) return true;
      return false;
    }

    [[nodiscard, gnu::always_inline]] constexpr bool
    contains(const vec<F, Dim> &p) const noexcept
    {
      for ( usize i = 0; i < Dim; ++i ) {
        if ( p.data[i] < min_corner.data[i] ) return false;
        if ( p.data[i] > max_corner.data[i] ) return false;
      }
      return true;
    }

    [[nodiscard, gnu::always_inline]] constexpr bool
    contains(const aligned_box &other) const noexcept
    {
      if ( other.is_empty() ) return true;
      for ( usize i = 0; i < Dim; ++i ) {
        if ( other.min_corner.data[i] < min_corner.data[i] ) return false;
        if ( other.max_corner.data[i] > max_corner.data[i] ) return false;
      }
      return true;
    }

    [[nodiscard, gnu::always_inline]] constexpr bool
    intersects(const aligned_box &other) const noexcept
    {
      if ( is_empty() || other.is_empty() ) return false;
      for ( usize i = 0; i < Dim; ++i ) {
        if ( min_corner.data[i] > other.max_corner.data[i] ) return false;
        if ( max_corner.data[i] < other.min_corner.data[i] ) return false;
      }
      return true;
    }

    constexpr aligned_box &
    extend(const vec<F, Dim> &p) noexcept
    {
      if ( is_empty() ) {
        for ( usize i = 0; i < Dim; ++i ) {
          min_corner.data[i] = p.data[i];
          max_corner.data[i] = p.data[i];
        }
        return *this;
      }
      for ( usize i = 0; i < Dim; ++i ) {
        if ( p.data[i] < min_corner.data[i] ) min_corner.data[i] = p.data[i];
        if ( p.data[i] > max_corner.data[i] ) max_corner.data[i] = p.data[i];
      }
      return *this;
    }

    constexpr aligned_box &
    extend(const aligned_box &other) noexcept
    {
      if ( other.is_empty() ) return *this;
      if ( is_empty() ) {
        *this = other;
        return *this;
      }
      for ( usize i = 0; i < Dim; ++i ) {
        if ( other.min_corner.data[i] < min_corner.data[i] ) min_corner.data[i] = other.min_corner.data[i];
        if ( other.max_corner.data[i] > max_corner.data[i] ) max_corner.data[i] = other.max_corner.data[i];
      }
      return *this;
    }

    [[nodiscard]] constexpr vec<F, Dim>
    center() const noexcept
    {
      [[maybe_unused]] const math::__impl::gradual_underflow fp{};
      vec<F, Dim> r{};
      constexpr F half_max = ieee::from_bits<F>(ieee::traits<F>::exp_mask - 1) * F(0.5);
      for ( usize i = 0; i < Dim; ++i ) {
        const F a = min_corner.data[i], b = max_corner.data[i];
        r.data[i] = a < -half_max || b > half_max ? a * F(0.5) + b * F(0.5) : (a + b) * F(0.5);
      }
      return r;
    }

    [[nodiscard, gnu::always_inline]] constexpr vec<F, Dim>
    diagonal() const noexcept
    {
      vec<F, Dim> r{};
      for ( usize i = 0; i < Dim; ++i ) r.data[i] = max_corner.data[i] - min_corner.data[i];
      return r;
    }

    [[nodiscard]] constexpr F
    volume() const noexcept
    {
      [[maybe_unused]] const math::__impl::gradual_underflow fp{};
      if ( is_empty() ) return F(0);
      for ( usize i = 0; i < Dim; ++i )
        if ( max_corner.data[i] == min_corner.data[i] ) return F(0);

      // Keep each positive width in [1, 2). With at most sixteen dimensions
      // the mantissa product stays below 65536, even for highly skewed boxes.
      constexpr F half_max = ieee::from_bits<F>(ieee::traits<F>::exp_mask - 1) * F(0.5);
      F product = F(1);
      int exponent = 0;
      for ( usize i = 0; i < Dim; ++i ) {
        const F a = min_corner.data[i], b = max_corner.data[i];
        const bool wide = a < F(0) && b > F(0) && (a < -half_max || b > half_max);
        const F width = wide ? b * F(0.5) - a * F(0.5) : b - a;
        if ( !ieee::is_finite(width) ) return width;
        const int power = mkbits::manip::ilogb(width);
        product *= mkbits::manip::scalbn(width, -power);
        exponent += power + int(wide);
      }
      return mkbits::manip::scalbn(product, exponent);
    }

    [[nodiscard, gnu::always_inline]] constexpr vec<F, Dim>
    corner(usize i) const noexcept
    {
      vec<F, Dim> r{};
      for ( usize a = 0; a < Dim; ++a ) {
        r.data[a] = ((i >> a) & 1ULL) ? max_corner.data[a] : min_corner.data[a];
      }
      return r;
    }
  };

  };      // namespace geometry
  };      // namespace math
};      // namespace micron
#if defined(__micron_fast_math)
__micron_math_precise_end
#endif
