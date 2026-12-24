//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../../src/math/round_decimal.hpp"

#include "../snowball/snowball.hpp"

__micron_math_precise_begin static f64
from_cents(i32 cents)
{
  // Keep the oracle independent of reciprocal multiplication under fast math.
  volatile f64 divisor = 100;
  return f64(cents) / divisor;
}

int
main()
{
  using namespace micron::math;
  using enum decimal_direction;

  sb::test_case("decimal halfway boundaries round away from zero without absorbing adjacent binary64 values");
  sb::require(round_decimal(2.15, 1), 2.2);
  sb::require(round_decimal(ieee::next_down(2.15), 1), 2.1);
  sb::require(round_decimal(ieee::next_up(2.15), 1), 2.2);
  sb::require(round_decimal(-1.475, 2), -1.48);
  sb::require(round_decimal(2.149, 1), 2.1);
  sb::require(round_decimal(626.3, -3), 1000.0);
  sb::require(round_decimal(1.98, -1), 0.0);
  sb::require(round_decimal(-50.55, -2), -100.0);
  sb::require(round_decimal(1.1, 1, away_from_zero), 1.1);
  sb::require(round_decimal(0.1, 1, toward_zero), 0.1);
  sb::require(round_decimal(ieee::next_up(1.1), 1, away_from_zero), 1.2);
  sb::require(round_decimal(ieee::next_down(1.1), 1, toward_zero), 1.0);
  sb::end_test_case();

  sb::test_case("rounding signed cents agrees with an integer quotient and remainder model");
  for ( i32 cents = -2050; cents <= 2050; ++cents ) {
    const f64 input = from_cents(cents);
    const u32 magnitude = cents < 0 ? -cents : cents;
    u32 step = 1;
    for ( i32 places = 2; places >= -2; --places, step *= 10 ) {
      for ( const auto mode : { nearest_away, toward_zero, away_from_zero } ) {
        const u32 remainder = magnitude % step;
        const bool increase = mode == nearest_away ? 2 * remainder >= step : mode == away_from_zero && remainder != 0;
        const f64 expected = from_cents((magnitude / step + increase) * step);
        const f64 result = round_decimal(input, places, mode);
        sb::require(ieee::to_bits(result), ieee::to_bits(cents < 0 ? -expected : expected));
        sb::require(ieee::to_bits(round_decimal(result, places, mode)), ieee::to_bits(result));
      }
    }
  }
  sb::end_test_case();

  sb::test_case("subnormal and overflowing decimal steps preserve sign, including unbounded caller precisions");
  constexpr f64 tiny = 0x1p-1074, largest = 0x1.fffffffffffffp1023;
  sb::require(ieee::to_bits(round_decimal(-tiny, 322)), ieee::to_bits(-0.0));
  sb::require(round_decimal(-tiny, 323), -2 * tiny);      // 5e-324 denotes this same binary64.
  sb::require(round_decimal(tiny, 323, away_from_zero), 2 * tiny);
  sb::require(round_decimal(tiny, 324, toward_zero), tiny);
  sb::require(round_decimal(largest, -308, toward_zero), 1e308);
  sb::require(ieee::to_bits(round_decimal(-largest, -308)), ieee::to_bits(ieee::inf_v<f64>(1)));
  sb::require(ieee::to_bits(round_decimal(-4., -2147483647 - 1)), ieee::to_bits(-0.0));
  sb::require(round_decimal(largest, 2147483647, away_from_zero), largest);
  sb::require(ieee::is_inf(round_decimal(1., -2147483647 - 1, away_from_zero)));
  sb::require(ieee::to_bits(round_decimal(-0., 3, away_from_zero)), ieee::to_bits(-0.0));
  const f64 nan = ieee::from_bits<f64>(0x7ff800000000003aull);
  sb::require(ieee::to_bits(round_decimal(nan, 1)), ieee::to_bits(nan));
  sb::end_test_case();
  return 1;
}

__micron_math_precise_end
