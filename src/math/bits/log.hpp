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
#include "../constants.hpp"
#include "../dd64.hpp"
#include "../ieee.hpp"
#include "coeff/log_f32.hpp"
#include "coeff/log_f64.hpp"
#include "impl.hpp"
#include "manip.hpp"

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
  namespace log_ns
  {

  // NOTE: reduce the significand into the interval from eleven sixteenths to eleven eighths
  // NOTE: the largest absolute residual in the table is one over one hundred twenty eight
  template<bool Single, bool Split = false, bool Binary = false>
  [[nodiscard, gnu::always_inline]] inline constexpr dd64
  __positive(u64 bits, f64 correction = 0.0) noexcept
  {
#if defined(__micron_compiler_clang)
#pragma clang fp reassociate(off)
#endif
    using namespace coeff::log_f64_data;
    constexpr u64 origin = 0x3fe6000000000000ULL;
    const u64 t = bits - origin;
    const f64 k = f64(i32(i64(t) >> 52));
    const u64 m_bits = origin + (t & ieee::traits<f64>::mant_mask);
    const f64 m = ieee::from_bits<f64>(m_bits);
    const auto &entry = __log_table[(t >> 45) & 127];
    const f64 inv = entry.inv;
    f64 r;
#if defined(__micron_x86_fma) || defined(__micron_arm_fma) || (defined(__micron_arch_arm64) && defined(__micron_arm_neon))
    if ( !__builtin_is_constant_evaluated() ) {
      r = hw::__madd_sd(m, inv, -1.0);
    } else
#endif
    {
      // NOTE: split the significand so both products are exact on unfused targets
      const f64 high = ieee::from_bits<f64>(m_bits & ~u64(255));
      r = dd::__keep(high * inv - 1.0) + dd::__keep(m - high) * inv;
    }

    const f64 z = r * r;
    const f64 p = hw::__madd_sd(r, 1.0 / 3.0, -0.5);
    const f64 q = hw::__madd_sd(r, 0.2, -0.25);
    const f64 a = Binary ? entry.hi : hw::__madd_sd(k, ln2_hi, entry.hi);
    const f64 b = Binary ? entry.lo : hw::__madd_sd(k, ln2_lo, entry.lo);
    if constexpr ( Single ) {
      const f64 low = hw::__madd_sd(z, hw::__madd_sd(z, q, p), b);
      if constexpr ( Binary ) return { hw::__madd_sd(a + (r + low), 0x1.71547652b82fep+0, k), 0.0 };
      return { a, dd::__keep(r + low) };
    } else if constexpr ( Split ) {
      // NOTE: a large exponent magnifies the quadratic rounding error when the base is near one
      const auto sum = dd::fast_two_sum(a, r);
      const f64 tail = hw::__madd_sd(z, hw::__madd_sd(r, -0.1, 1.0 / 9), hw::__madd_sd(r, -0.125, 1.0 / 7));
      const f64 head = hw::__madd_sd(r, -1.0 / 6, 0.2);
      const f64 rest = hw::__madd_sd(z, hw::__madd_sd(z, tail, head), hw::__madd_sd(r, -0.25, 1.0 / 3));
      const f64 corr = hw::__madd_sd(z * r, rest, b);
      const auto d = dd::fast_two_sum(sum.hi, -0.5 * z);
#if defined(__micron_hw_fma)
      const f64 err = hw::__madd_sd(-0.5 * r, r, 0.5 * z);
#else
      const f64 rh = ieee::from_bits<f64>(ieee::to_bits(r) & ~u64(0x7ffffff));
      const f64 rl = r - rh;
      const f64 err = -0.5 * (((rh * rh - z) + 2 * rh * rl) + rl * rl);
#endif
      return dd::fast_two_sum(d.hi, d.lo + sum.lo + (corr + err));
    } else {
      const f64 h = hw::__madd_sd(r, 1.0 / 7.0, -1.0 / 6.0);
      const f64 u = hw::__madd_sd(z, -0.125, h);
      const f64 poly = hw::__madd_sd(z * z, u, hw::__madd_sd(z, q, p));
      const f64 low = hw::__madd_sd(z, poly, b + correction);
      if constexpr ( Binary ) return { hw::__madd_sd(a + (r + low), 0x1.71547652b82fep+0, k), 0.0 };
      return { a, dd::__keep(r + low) };
    }
  }

  [[nodiscard, gnu::always_inline]] inline constexpr u64
  __normalize(u64 bits) noexcept
  {
    if ( bits < (u64(1) << 52) ) [[unlikely]]
      return ieee::to_bits(f64(bits)) - (u64(1074) << 52);
    return bits;
  }

  template<int Base, bool PlusOne = false, typename F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  __log(F x) noexcept
  {
    constexpr bool single = sizeof(F) == sizeof(f32);
    constexpr u64 unit = u64(1) << 52;
    constexpr u64 infinity = ieee::traits<f64>::exp_mask;
    f64 u = f64(x);
    f64 c = 0.0;
    if constexpr ( PlusOne ) {
      if ( manip::fabs(x) < (single ? 0x1p-25 : 0x1p-54) ) [[unlikely]] return x;
      u = hw::fp_barrier(1.0 + f64(x));
    }
    u64 bits = ieee::__classification_bits(u);
    if ( bits - unit >= infinity - unit ) [[unlikely]] {
      if ( ieee::is_nan(x) || bits == infinity ) return x;
      if constexpr ( single && !PlusOne ) {
        // NOTE: recover the integer significand before widening a flushed subnormal
        const u32 raw = ieee::__classification_bits(x);
        if ( raw - 1 < 0x007fffffu ) return F(__log<Base>(f64(raw) * 0x1p-149));
        if ( raw > 0x80000000u ) return ieee::qnan_v<F>();
      }
      if ( (bits << 1) == 0 ) return ieee::inf_v<F>(1);
      if ( bits >> 63 ) return ieee::qnan_v<F>();
      bits = __normalize(bits);
    }
    if constexpr ( PlusOne && !single ) {
      const f64 error = x > 1.0 ? 1.0 - hw::fp_barrier(u - x) : x - hw::fp_barrier(u - 1.0);
      c = error / u;
    }
    const auto value = __positive<single, false, Base == 2>(bits, c);
    if constexpr ( Base == 10 ) return F(value.to_double() * 0x1.bcb7b1526e50ep-2);
    return F(value.to_double());
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  log_f64(f64 x) noexcept
  {
    return __log<0>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  log_f32(f32 x) noexcept
  {
    return __log<0>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  log1p_f64(f64 x) noexcept
  {
    return __log<0, true>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  log1p_f32(f32 x) noexcept
  {
    return __log<0, true>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  log2_f64(f64 x) noexcept
  {
    return __log<2>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  log2_f32(f32 x) noexcept
  {
    return __log<2>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  log10_f64(f64 x) noexcept
  {
    return __log<10>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  log10_f32(f32 x) noexcept
  {
    return __log<10>(x);
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  log(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::log(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(log_f32(f32(x)));
    else
      return F(log_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  log2(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::log2(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(log2_f32(f32(x)));
    else
      return F(log2_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  log10(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::log10(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(log10_f32(f32(x)));
    else
      return F(log10_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  log1p(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::log1p(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(log1p_f32(f32(x)));
    else
      return F(log1p_f64(f64(x)));
  }

  [[nodiscard, gnu::flatten]] inline constexpr dd64
  log_dd_kernel_f64(f64 x) noexcept
  {
    using namespace coeff::log_f64_data;

    int k;
    f64 m = manip::frexp<f64>(x, &k);
    if ( m < 0x1.6a09e667f3bcdp-1 ) {
      m = m + m;
      k -= 1;
    }
    // sterbenz f and q
    const f64 f = m - 1.0;
    const f64 q = 2.0 + f;

    const dd64 s = dd::div(dd64{ f, 0.0 }, dd64{ q, 0.0 });

    // f**2/2 exactly
    const dd64 ff = dd::two_prod(f, f);
    const dd64 hfsq{ ff.hi * 0.5, ff.lo * 0.5 };

    // s**2 in dd64 for the polynomial argument
    const dd64 z_dd = dd::mul(s, s);
    const f64 z = z_dd.hi;
    const f64 w = z * z;

    // Remez polynomial in z, w
    f64 t1 = hw::fmadd_sd(Lg6, w, Lg4);
    t1 = hw::fmadd_sd(t1, w, Lg2);
    t1 = t1 * w;
    f64 t2 = hw::fmadd_sd(Lg7, w, Lg5);
    t2 = hw::fmadd_sd(t2, w, Lg3);
    t2 = hw::fmadd_sd(t2, w, Lg1);
    t2 = t2 * z;
    const f64 R = t1 + t2;

    // log(1+f) = (f - f**2/2) + s x (f**2/2 + R)
    const dd64 hfsq_plus_R = dd::add(hfsq, R);
    const dd64 corr = dd::mul(s, hfsq_plus_R);
    const dd64 f_minus_hfsq = dd::sub(dd64{ f, 0.0 }, hfsq);
    const dd64 log_m_dd = dd::add(f_minus_hfsq, corr);

    // k x ln2
    const dd64 ln2_dd{ ln2_hi, ln2_lo };
    const dd64 k_ln2 = dd::mul(ln2_dd, dd64{ f64(k), 0.0 });

    return dd::add(k_ln2, log_m_dd);
  }

  [[nodiscard, gnu::flatten]] inline constexpr dd64
  log_dd_f64_with_special(f64 x, bool *handled) noexcept
  {

    if ( ieee::is_nan(x) ) {
      *handled = true;
      return dd64{ x, 0.0 };
    }
    if ( x < 0 ) {
      *handled = true;
      return dd64{ ieee::qnan_v<f64>(), 0.0 };
    }
    if ( x == 0 ) {
      *handled = true;
      return dd64{ ieee::inf_v<f64>(1), 0.0 };
    }
    if ( ieee::is_inf(x) ) {
      *handled = true;
      return dd64{ x, 0.0 };
    }
    *handled = false;
    return log_dd_kernel_f64(x);
  }

  };      // namespace log_ns
  };      // namespace mkbits
  };      // namespace math
};      // namespace micron

__micron_pop_options