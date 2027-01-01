//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "exp.hpp"
#include "log.hpp"
#include "sqrt.hpp"

__micron_push_options __micron_optimize_no_fast_math namespace micron::math::mkbits::sqrt_ns
{
  // roots of degree two or greater always have a normal result for finite nonzero inputs
  template<bool Single> [[nodiscard, gnu::always_inline]] inline constexpr f64 __root_positive(u64 bits, i64 n) noexcept
  {
#if defined(__micron_compiler_clang)
#pragma clang fp reassociate(off)
#endif
    const f64 d = f64(n);
    const f64 inv = 1.0 / d;
    const auto l = log_ns::__positive<Single>(bits);
    if constexpr ( Single ) {
      return exp_ns::__finish<true>(exp_ns::__reduce<0, true>(l.to_double() * inv));
    } else {
      // carry the quotient residual into range reduction even for a constant reciprocal
      const f64 q = dd::__keep(l.hi * inv);
      f64 r;
#if defined(__micron_hw_fma)
      if !consteval {
        r = hw::__madd_sd(-q, d, l.hi);
      } else
#endif
      {
        // split by significand bits so fast math cannot reassociate the product residual
        const auto high = [](f64 v) { return ieee::from_bits<f64>(ieee::to_bits(v) & ~u64(0x7ffffff)); };
        const f64 qh = high(q), dh = high(d);
        const f64 ql = dd::__keep(q - qh), dl = dd::__keep(d - dh);
        const f64 lead = dd::__keep(l.hi - qh * dh);
        r = dd::__keep(lead - (ql * dh + qh * dl)) - ql * dl;
      }
      return exp_ns::__finish<true>(exp_ns::__reduce<0, false, true>(q, (r + l.lo) * inv));
    }
  }

  template<ieee754_floating F> [[nodiscard, gnu::always_inline]] inline constexpr F __root_reciprocal(F x) noexcept
  {
    using T = ieee::traits<F>;
    using U = typename T::uint_type;
    constexpr U unit = T::implicit_one;
    constexpr U large = T::exp_mask - 2 * unit;
    const U raw = ieee::__classification_bits(x);
    const U mag = raw & ~T::sign_mask;
    const U sign = raw & T::sign_mask;
    if ( mag - unit >= large - unit ) [[unlikely]] {
      if ( mag <= unit / 4 ) return ieee::__special_value<F>(T::exp_mask | sign);
      if ( mag >= T::exp_mask ) return mag == T::exp_mask ? ieee::from_bits<F>(sign) : x;
      // scale the significand as an integer to survive hosts that flush subnormals
      if ( mag < unit ) {
        const F a = ieee::from_bits<F>(large) / hw::fp_barrier(F(mag) / F(unit));
        return ieee::from_bits<F>(ieee::to_bits(a) | sign);
      }
      const F a = ieee::from_bits<F>(mag - U(T::exp_bias - 1) * unit);
      const U q = U(F(unit) / a);
      // NOTE: the exact numerator is a multiple of the word modulus so the low product gives the sign of the midpoint error
      const U error = (2 * q + 1) * (unit | (mag & T::mant_mask));
      return ieee::from_bits<F>((q + (error >> (T::bits - 1))) | sign);
    }
    return F(1) / x;
  }

  template<ieee754_floating F>
    requires(sizeof(F) == 4 || sizeof(F) == 8
#if defined(__micron_arch_wasm_any)
             || sizeof(F) == 16
#endif
             )
  [[nodiscard, gnu::always_inline]] inline constexpr F nth_root(F x, i64 n) noexcept
  {
    using T = ieee::traits<F>;
    using U = typename T::uint_type;
    if ( n == 0 ) return ieee::qnan_v<F>();
    if ( n == 1 ) return x;
    if ( n == -1 ) return __root_reciprocal(x);
    if ( n == -2 ) {
      if ( ieee::is_zero(x) ) return ieee::inf_v<F>();
      if consteval {
        if ( ieee::is_nan(x) || x < F(0) ) return ieee::qnan_v<F>();
      }
      return F(1) / sqrt_ns::sqrt(x);
    }
    if ( n == 3 ) return sqrt_ns::cbrt(x);
    if ( n == 2 || n == 4 ) {
      const F s = sqrt_ns::sqrt(x);
      return manip::fabs(n == 2 ? s : sqrt_ns::sqrt(s));
    }
    const U raw = ieee::__classification_bits(x);
    const U mag = raw & ~(U(n) << (T::bits - 1));
    const U sign = raw & T::sign_mask;
    // retaining the sign for even degrees puts domain errors outside the positive finite interval
    if ( mag - 1 >= T::exp_mask - 1 ) [[unlikely]] {
      if ( (raw << 1) == 0 ) return ieee::__special_value<F>((n & 1 ? sign : U(0)) | (n < 0 ? T::exp_mask : U(0)));
      if ( mag & T::sign_mask ) return ieee::qnan_v<F>();
      if ( mag > T::exp_mask ) return x;
      return n < 0 ? ieee::from_bits<F>(sign) : x;
    }

    F y;
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) {
      namespace wm = micron::wasm::math;
      y = wm::__ddexp(wm::__dddiv(wm::__ddlog(ieee::from_bits<F>(mag)), F(n)));
    } else
#endif
        if constexpr ( sizeof(F) == 4 ) {
      const u64 bits = mag < T::implicit_one ? ieee::to_bits(f64(mag) * 0x1p-149) : (u64(mag) << 29) + (u64(1023 - 127) << 52);
      y = F(__root_positive<true>(bits, n));
    } else {
      y = F(__root_positive<false>(log_ns::__normalize(mag), n));
    }
    return ieee::from_bits<F>(ieee::to_bits(y) | sign);
  }
}
__micron_pop_options
