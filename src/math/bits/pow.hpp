//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits.hpp"
#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../__asm/hw.hpp"
#include "../bits.hpp"
#include "../dd64.hpp"
#include "../ieee.hpp"
#include "exp.hpp"
#include "log.hpp"
#include "manip.hpp"
#include "round.hpp"
#include "sqrt.hpp"

#if defined(__micron_arch_wasm_any)
#include "../../bits/wasm/math/extended.hpp"
#endif
// NOTE: we __must__ disable fast-math and associated opts since reordering/collapsing fp operations will yield *wrong* results
__micron_push_options __micron_optimize_no_fast_math namespace micron
{
  namespace math
  {
  namespace mkbits
  {
  namespace pow_ns
  {

  namespace __impl
  {

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr int
  classify_integer(F y) noexcept
  {
    if ( ieee::is_nan(y) || ieee::is_inf(y) ) return 0;
    using T = ieee::traits<F>;
    using U = typename T::uint_type;
    U bits = ieee::to_bits(manip::fabs(y));
    int e = int((bits & T::exp_mask) >> T::mant_bits) - T::exp_bias;
    if ( e < 0 ) return 0;
    if ( e > int(T::mant_bits) ) return 1;
    U frac_mask = (U(1) << (T::mant_bits - e)) - 1;
    if ( (bits & T::mant_mask & frac_mask) != 0 ) return 0;
    if ( e == 0 ) return 2;
    return ((bits >> (T::mant_bits - e)) & 1) ? 2 : 1;
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::flatten]] inline constexpr F
  pow_int(F x, long long n) noexcept
  {
    if ( n == 0 ) return F(1);
    bool neg = n < 0;
    unsigned long long un = neg ? static_cast<unsigned long long>(-n) : static_cast<unsigned long long>(n);
    F base = x;
    F r = F(1);
    while ( un > 0 ) {
      if ( un & 1 ) r = r * base;
      base = base * base;
      un >>= 1;
    }
    return neg ? F(F(1) / r) : r;
  }

  };      // namespace __impl

  template<ieee754_floating F>
  [[nodiscard, gnu::flatten]] inline constexpr F
  pow(F x, F y) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::pow(x, y);
#endif
    if ( ieee::to_bits(manip::fabs(y)) == 0 || ieee::to_bits(x) == ieee::to_bits(F(1)) ) return F(1);
    if ( ieee::is_nan(x) || ieee::is_nan(y) ) return ieee::qnan_v<F>();
    const F ax = manip::fabs(x);
    const F ay = manip::fabs(y);
    if ( ieee::is_inf(y) ) [[unlikely]] {
      if ( ax == F(1) ) return F(1);
      return (y > F(0)) == (ax < F(1)) ? F(0) : ieee::inf_v<F>(0);
    }

    bool odd = false;
    if ( manip::signbit(x) ) [[unlikely]] {
      const int kind = __impl::classify_integer(y);
      if ( kind == 0 && ax != F(0) && !ieee::is_inf(ax) ) return ieee::qnan_v<F>();
      odd = kind == 2;
    }
    if ( ax == F(0) || ieee::is_inf(ax) ) [[unlikely]] {
      if ( (ax == F(0)) == (y < F(0)) ) return ieee::inf_v<F>(odd ? 1 : 0);
      return odd ? F(-0.0) : F(0);
    }
    if ( ax == F(1) ) return odd ? F(-1) : F(1);
    if ( y == F(0.5) ) return hw::sqrt(x);
    if ( ay <= F(8) && F(i32(y)) == y ) {
      if ( y == F(1) ) return x;
      if ( y == F(2) ) return x * x;
      if ( y == F(-1) ) return F(1) / x;
      if ( y > F(0) || ax < F(0x1p15) ) return __impl::pow_int(x, i32(y));
    }

    // NOTE: the closest representable base to unity already overflows or underflows here
    if ( ay >= F(0x1p63) ) [[unlikely]]
      return (y > F(0)) == (ax < F(1)) ? F(0) : ieee::inf_v<F>(0);

    const u64 bits = log_ns::__normalize(ieee::to_bits(f64(ax)));
    f64 r;
    if constexpr ( sizeof(F) == sizeof(f32) ) {
      const f64 p = f64(y) * log_ns::__positive<false>(bits).to_double();
      if ( p < -105.0 ) r = 0.0;
      else if ( p > 90.0 ) r = ieee::inf_v<f64>(0);
      else r = exp_ns::__finish<true>(exp_ns::__reduce<0, true>(p));
    } else {
      const dd64 l = log_ns::__positive<false, true>(bits);
      // NOTE: retain the product error through exponential range reduction
#if defined(__micron_arch_x86) && defined(__micron_x86_fma)
      // NOTE: keep the residual in hardware when scalar expressions use the x87 stack
      const f64 product = dd::__keep(f64(y) * l.hi);
      const dd64 p{ product, hw::__madd_sd(f64(y), l.hi, -product) };
#elif defined(__micron_hw_fma)
      const auto p = dd::two_prod(f64(y), l.hi);
#else
      // NOTE: the bounded exponent and logarithm make both splits safe from overflow
      const f64 ah = ieee::from_bits<f64>(ieee::to_bits(f64(y)) & ~u64(0x7ffffff));
      const dd64 a{ ah, dd::__keep(f64(y) - ah) };
      const f64 bh = ieee::from_bits<f64>(ieee::to_bits(l.hi) & ~u64(0x7ffffff));
      const dd64 b{ bh, dd::__keep(l.hi - bh) };
      const f64 product = dd::__keep(f64(y) * l.hi);
      const dd64 p{ product, (((a.hi * b.hi - product) + a.hi * b.lo) + a.lo * b.hi) + a.lo * b.lo };
#endif
      if ( p.hi < -746.0 ) r = 0.0;
      else if ( p.hi > 710.0 ) r = ieee::inf_v<f64>(0);
      else {
        const f64 tail = hw::__madd_sd(f64(y), l.lo, p.lo);
        r = exp_ns::__finish<false>(exp_ns::__reduce<0, false, true>(p.hi, tail));
      }
    }
    return odd ? F(-r) : F(r);
  }

  };      // namespace pow_ns
  };      // namespace mkbits
  };      // namespace math
};      // namespace micron

__micron_pop_options