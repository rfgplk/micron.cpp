//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../string/conversions/parse_float.hpp"
#include "decimal.hpp"

#include "__precision.hpp"

__micron_math_precise_begin namespace micron::math
{

  enum class decimal_direction : u8 { nearest_away, toward_zero, away_from_zero };

  namespace detail
  {
  // The coefficient has at most 17 decimal digits and the exponent lies in [-340, 309].
  template<__impl::binary_real F>
  constexpr F
  scaled_coefficient(u64 coefficient, i32 exponent) noexcept
  {
    if ( !coefficient ) return 0;
    using Real = micron::conditional_t<sizeof(F) == 4, f32, f64>;
    Real value = 0;
    if ( micron::__impl::__pf::__exact<Real>(coefficient, exponent, false, value) ) return value;
    char number[32];
    const char *end = number + sizeof(number);
    char *cursor = number + sizeof(number);
    const auto prepend = [&](u64 digits) {
      do {
        *--cursor = char('0' + digits % 10);
        digits /= 10;
      } while ( digits );
    };
    prepend(u32(exponent < 0 ? -exponent : exponent));
    if ( exponent < 0 ) *--cursor = '-';
    *--cursor = 'e';
    prepend(coefficient);
    if constexpr ( sizeof(F) == 4 )
      (void)micron::try_parse_float(cursor, usize(end - cursor), value);
    else
      (void)micron::try_parse_double(cursor, usize(end - cursor), value);
    return value;
  }
  }      // namespace detail

  // Decimal grid points and half-way values round directly to the input precision.
  // This retains 1.1 at one place and treats the representation of 2.15 as a decimal tie.
  template<__impl::binary_real F>
  [[nodiscard]] constexpr F round_decimal(F value, i32 places, decimal_direction direction = decimal_direction::nearest_away) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( value == 0 || !ieee::is_finite(value) || places > 340 ) return value;
    const bool negative = ieee::sign_of(value) != 0;
    const F magnitude = negative ? -value : value;
    if ( places < -309 ) {
      if ( direction == decimal_direction::away_from_zero ) return ieee::inf_v<F>(negative);
      return negative ? -F{ 0 } : F{ 0 };
    }

    // In this range the grid integer and its half step are exact. Compare
    // with the rounded grid points to correct a product rounded onto a boundary.
    constexpr F limit = F(u64(1) << (ieee::traits<F>::mant_bits - 1));
    if ( places >= -10 && places <= 10 && magnitude < limit ) {
      const F factor = F(micron::__impl::__pf::__pow10_exact[places < 0 ? -places : places]);
      const F scaled = places < 0 ? magnitude / factor : magnitude * factor;
      if ( scaled < limit ) {
        const auto grid = [&](F n) { return places < 0 ? n * factor : n / factor; };
        F lower = F(u64(scaled));
        if ( grid(lower) > magnitude ) --lower;
        const F down = grid(lower), up = grid(lower + 1);
        if ( down == magnitude || up == magnitude ) return value;
        const bool increase = direction == decimal_direction::away_from_zero
                              || (direction == decimal_direction::nearest_away && magnitude >= grid(lower + F(.5)));
        const F result = increase ? up : down;
        return negative ? -result : result;
      }
    }

    micron::__impl::__dec::__decimal digits{};
    bool sign = false;
    (void)__impl::unpack_binary64(magnitude, digits, sign);
    const i32 keep = digits.point + places;
    if ( keep >= (sizeof(F) == 4 ? 9 : 17) || keep >= i32(digits.ndigits) ) return value;
    u64 coefficient = 0;
    for ( i32 i = 0; i < keep; ++i ) coefficient = 10 * coefficient + digits.d[i];
    const F down = detail::scaled_coefficient<F>(coefficient, -places);
    if ( down == magnitude ) return value;
    const F up = detail::scaled_coefficient<F>(coefficient + 1, -places);
    if ( up == magnitude ) return value;
    bool increase = direction == decimal_direction::away_from_zero;
    if ( direction == decimal_direction::nearest_away && keep >= 0 )
      increase = digits.d[keep] >= 5 || detail::scaled_coefficient<F>(10 * coefficient + 5, -places - 1) == magnitude;
    const F rounded = increase ? up : down;
    return negative ? -rounded : rounded;
  }

  [[nodiscard]] constexpr f64 round_decimal(f64 value, i32 places, decimal_direction direction = decimal_direction::nearest_away) noexcept
  {
    return round_decimal<f64>(value, places, direction);
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool round_decimal(const In &input, Out &output, i32 places,
                                             decimal_direction direction = decimal_direction::nearest_away) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return round_decimal(value, places, direction); });
  }

}      // namespace micron::math

__micron_math_precise_end
