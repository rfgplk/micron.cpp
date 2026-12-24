//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../types.hpp"
#include "../bits/impl.hpp"
#include "../ieee.hpp"
#include "common.hpp"
#include "concepts.hpp"
#include "trapezoid.hpp"

namespace micron
{
namespace math
{
namespace integrate
{

namespace __impl_newton_cotes
{

// Integrate each Lagrange basis polynomial exactly on the integer grid.
// 2520 is lcm(1,...,9). With at most eight factors the sum of absolute
// scaled terms is at most 2520 * 10 * 19^8, which fits a signed 64-bit word.
template<usize Order, ieee754_floating F, bool Open> struct weights {
  static_assert(Order >= 1 && Order <= 8, "Newton-Cotes order must be in [1, 8]");
  F values[Order + 1]{};

  consteval weights()
  {
    constexpr i64 scale = 2520;
    constexpr i64 upper = Order + (Open ? 2 : 0);
    for ( usize i = 0; i <= Order / 2; ++i ) {
      i64 coefficients[Order + 1]{ 1 };
      i64 denominator = scale;
      usize degree = 0;
      for ( usize j = 0; j <= Order; ++j ) {
        if ( i == j ) continue;
        const i64 node = i64(j) + (Open ? 1 : 0);
        denominator *= i64(i) - i64(j);
        for ( usize k = ++degree; k > 0; --k ) coefficients[k] = coefficients[k - 1] - node * coefficients[k];
        coefficients[0] *= -node;
      }
      i64 numerator = 0;
      i64 power = upper;
      for ( usize k = 0; k <= Order; ++k ) {
        numerator += coefficients[k] * power * (scale / i64(k + 1));
        power *= upper;
      }
      if constexpr ( sizeof(F) < sizeof(f64) )
        values[i] = values[Order - i] = F(f64(numerator) / f64(denominator));
      else
        values[i] = values[Order - i] = F(numerator) / F(denominator);
    }
  }
};

template<usize Order, ieee754_floating F, bool Open> inline constexpr weights<Order, F, Open> rule{};

template<usize Order, ieee754_floating F, bool Open>
[[nodiscard]] inline constexpr F
table_weight(usize index) noexcept
{
  return index <= Order ? rule<Order, F, Open>.values[index] : F(0);
}

};      // namespace __impl_newton_cotes

template<usize Order, ieee754_floating F>
[[nodiscard]] inline constexpr F
closed_newton_cotes_weight(usize index) noexcept
{
  return __impl_newton_cotes::table_weight<Order, F, false>(index);
}

template<usize Order, ieee754_floating F>
[[nodiscard]] inline constexpr F
open_newton_cotes_weight(usize index) noexcept
{
  return __impl_newton_cotes::table_weight<Order, F, true>(index);
}

template<usize Order, ieee754_floating F, callable_real<F> Fn>
  requires(Order >= 1 && Order <= 8)
[[nodiscard]] inline F
newton_cotes(Fn f, F a, F b, usize panels = Order, accumulation_policy policy = accumulation_policy::fast) noexcept
{
  if ( panels == 0 || a == b ) return F(0);
  const F h = (b - a) / F(panels);
  __impl_accumulate::runtime_sum<F> total{ policy };
  usize first = 0;
  for ( ; panels - first >= Order; first += Order ) {
    F panel = F(0);
    for ( usize j = 0; j <= Order; ++j ) {
      const F x = math::fma<F>(F(first + j), h, a);
      panel += closed_newton_cotes_weight<Order, F>(j) * f(x);
    }
    total.add(h * panel);
  }
  if ( first < panels ) {
    const F tail_a = math::fma<F>(F(first), h, a);
    total.add(trapezoid<F>(f, tail_a, b, panels - first));
  }
  return total.get();
}

template<usize Order, ieee754_floating F, callable_real<F> Fn>
  requires(Order >= 1 && Order <= 8)
[[nodiscard]] inline F
newton_cotes_open(Fn f, F a, F b, accumulation_policy policy = accumulation_policy::fast) noexcept
{
  const F h = (b - a) / F(Order + 2);
  __impl_accumulate::runtime_sum<F> total{ policy };
  for ( usize j = 0; j <= Order; ++j ) {
    const F x = math::fma<F>(F(j + 1), h, a);
    total.add(open_newton_cotes_weight<Order, F>(j) * f(x));
  }
  return h * total.get();
}

template<ieee754_floating F, callable_real<F> Fn>
[[nodiscard]] inline F
boole(Fn f, F a, F b, usize panels = 4, accumulation_policy policy = accumulation_policy::fast) noexcept
{
  return newton_cotes<4, F>(f, a, b, panels, policy);
}

};      // namespace integrate
};      // namespace math
};      // namespace micron
