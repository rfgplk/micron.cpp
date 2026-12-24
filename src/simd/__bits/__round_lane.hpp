//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../type_traits.hpp"
#include "../../types.hpp"

namespace micron::simd::__bits
{

// SSE2 and ARMv7 have no vector round-to-integral instruction. Work on
// magnitudes so rounding a negative fraction to zero retains the sign bit.
template<typename F>
inline F
__round_lane(F x, int mode) noexcept
{
  using U = micron::conditional_t<sizeof(F) == 4, u32, u64>;
  constexpr unsigned mantissa = sizeof(F) == 4 ? 23 : 52;
  constexpr unsigned bias = sizeof(F) == 4 ? 127 : 1023;
  constexpr U sign = U(1) << (sizeof(U) * 8 - 1);
  constexpr U one = U(bias) << mantissa;
  constexpr U half = U(bias - 1) << mantissa;
  const U bits = __builtin_bit_cast(U, x);
  const U mag = bits & ~sign;
  const unsigned exp = static_cast<unsigned>(mag >> mantissa);
  if ( !mag || exp >= bias + mantissa ) return x;
  const bool away = mode == ((bits & sign) ? 1 : 2);
  if ( exp < bias ) {
    const U result = (bits & sign) | ((away || (!mode && mag > half)) ? one : U(0));
    return __builtin_bit_cast(F, result);
  }

  const U step = U(1) << (bias + mantissa - exp);
  const U frac = mag & (step - 1);
  const bool up = away || (!mode && (frac > step / 2 || (frac == step / 2 && (mag & step))));
  const U result = bits - frac + (frac && up ? step : U(0));
  return __builtin_bit_cast(F, result);
}

};      // namespace micron::simd::__bits
