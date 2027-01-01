//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// sqrt rsqrt cbrt hypot live here
//  sqrt  = hardware sqrt
//  rsqrt = 1/sqrt with policy-driven precision
//  hypot = Borges alg

#include "../../bits.hpp"
#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../__asm/hw.hpp"
#include "../bits.hpp"
#include "../dd64.hpp"
#include "../ieee.hpp"
#include "../policy.hpp"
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
  namespace sqrt_ns
  {

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  sqrt(F x) noexcept
  {
    if constexpr ( ieee::__has_bits<F> ) {
      if consteval {
        if ( ieee::is_nan(x) || x == F(0) ) return x;
        if ( x < F(0) ) return ieee::qnan_v<F>();
      }
#if defined(__micron_fast_math) && !defined(__micron_arch_wasm_any)
      // reconstruct denormals from the integer significand when the host flushes inputs
      using T = ieee::traits<F>;
      const auto bits = ieee::__classification_bits(x);
      if ( (bits & ~T::sign_mask) - 1 < T::mant_mask ) [[unlikely]] {
        if ( bits & T::sign_mask ) return ieee::qnan_v<F>();
        if constexpr ( sizeof(F) == 4 )
          return F(hw::sqrt_ss(f32(bits << 1)) * 0x1p-75f);
        else
          return F(hw::sqrt_sd(f64(bits)) * 0x1p-537);
      }
#endif
    }
    return hw::sqrt<F>(x);
  }

  template<ieee754_floating F, policy::policy_tag P = policy::default_tag<F>>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  rsqrt(F x, P = {}) noexcept
  {
#if defined(__micron_arch_wasm_any)
    policy::__validate_extended<F, P>();
    if constexpr ( sizeof(F) == 16 ) return F(1) / micron::wasm::math::sqrt(x);
    if !consteval {
      return F(1) / __builtin_elementwise_abs(hw::sqrt(x));
    }
#endif
    if constexpr ( ieee::__has_bits<F> ) {
      const auto bits = ieee::__classification_bits(x);
      if consteval {
        if ( ieee::is_nan(x) ) return x;
        if ( x < F(0) ) return ieee::qnan_v<F>();
      } else {
#if defined(__micron_x86_sse) || defined(__micron_arm_neon)
        if constexpr ( micron::is_same_v<P, policy::fast_tag> && sizeof(F) == 4 ) {
          if ( bits - 0x00800000u < 0x7f000000u ) [[likely]]
            return hw::__rsqrt_fast_ss(x);
        }
#endif
#if defined(__micron_arch_amd64) && defined(__micron_x86_fma)
        if constexpr ( micron::is_same_v<P, policy::fast_tag> && sizeof(F) == 8 ) {
          constexpr u64 lower = ieee::to_bits(f64(0x1p-126));
          constexpr u64 upper = ieee::to_bits(f64(0x1.fffffep127));
          if ( bits - lower <= upper - lower ) [[likely]]
            return hw::__rsqrt_fast_sd(x);
        }
#endif
      }
      if ( (bits << 1) == 0 ) [[unlikely]]
        return ieee::inf_v<F>();
    }
    return F(1) / sqrt_ns::sqrt(x);
  }

  namespace __cbrt_impl
  {

  // four thirds of the exponent bias minus a quarter centers the reciprocal cube root seed
  template<typename F> inline constexpr auto bias = [] {
    using T = ieee::traits<F>;
    using U = typename T::uint_type;
    return (U(16 * T::exp_bias - 3) << (T::mant_bits - 2)) / 3;
  }();

  template<typename F, typename I>
  [[nodiscard, gnu::always_inline]] inline constexpr I
  seed(I mag) noexcept
  {
    using U = typename ieee::traits<F>::uint_type;
    constexpr int shift = sizeof(F) * 4;
    return bias<F> - (mag >> shift) * ((U(1) << shift) / U(3));
  }

  template<typename F, typename V>
  [[nodiscard, gnu::always_inline]] inline constexpr V
  refine(V x, V y) noexcept
  {
#if defined(__micron_compiler_clang)
#pragma clang fp reassociate(off)
#endif
    // grouping the products keeps both factors normal at either exponent limit
    const V t = (x * y) * (y * y);
    // interpolate the reciprocal cube root at chebyshev nodes on the scaled interval
    if constexpr ( sizeof(F) == 4 ) {
      // the interval spans 622 to 754 thousandths
#if defined(__micron_hw_fma)
      y *= F(0x1.c3ba1ap0f) - t * (F(0x1.492caap0f) - t * F(0x1.11817ep-1f));
#else
      // one extra term compensates for separate rounding in the residual
      const V lo = F(0x1.f5ee86p0f) - t * F(0x1.127b56p1f);
      const V hi = F(0x1.c8be88p0f) - t * F(0x1.35dee4p-1f);
      y *= lo + (t * t) * hi;
#endif
    } else {
      // the interval spans 624 to 746 thousandths
      const V lo = F(0x1.1039c74d63518p1) - t * F(0x1.8ea42fe5fadf9p1);
      const V hi = F(0x1.f3de5e4f6901dp1) - t * F(0x1.54eb32d0b9c8fp1);
      const V z = t * t;
      y *= lo + z * (hi + z * F(0x1.7ee1c6fd9105cp-1));
    }

    // correct the root with the binomial series for one minus e to the power minus two thirds
    const V r = (x * y) * y;
    const V e = F(1) - r * y;
    if constexpr ( sizeof(F) == 4 )
      return r + e * (r * F(2.0 / 3.0));
    else
      return r + e * (r * (F(2.0 / 3.0) + e * F(5.0 / 9.0)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  normal(F x) noexcept
  {
    return refine<F>(x, ieee::from_bits<F>(seed<F>(ieee::to_bits(x))));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::cold, gnu::noinline]] inline constexpr F
  special(F x) noexcept
  {
    using T = ieee::traits<F>;
    const auto mag = ieee::__classification_bits(x) & ~T::sign_mask;
    if ( mag == 0 || mag >= T::exp_mask ) return x;
    // convert the integer significand before scaling so denormals survive flush to zero
    if constexpr ( sizeof(F) == 4 )
      return manip::copysign(normal(F(mag * 2)) * F(0x1p-50), x);
    else
      return manip::copysign(normal(F(mag)) * F(0x1p-358), x);
  }

  };      // namespace __cbrt_impl

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  cbrt(F x) noexcept
  {
    if constexpr ( sizeof(F) == 4 || sizeof(F) == 8 ) {
      using T = ieee::traits<F>;
      const auto bits = ieee::__classification_bits(x);
      const auto mag = bits & ~T::sign_mask;
      if consteval {
        if ( mag == 0 || mag >= T::exp_mask ) return x;
        // use the full cube residual in constant evaluation where contraction is unavailable
        const int k = manip::ilogb(x) / 3;
        const f64 m = f64(manip::ldexp(manip::fabs(x), -3 * k));
        const f64 a = __cbrt_impl::normal(m);
        const auto cube = dd::mul(dd::two_prod(a, a), a);
        const F root = F(a + ((m - cube.hi) - cube.lo) / (3 * a * a));
        return manip::copysign(manip::ldexp(root, k), x);
      }
      if ( mag - T::implicit_one >= T::exp_mask - T::implicit_one ) [[unlikely]] return __cbrt_impl::special(x);
      const auto seed = __cbrt_impl::seed<F>(mag) | (bits & T::sign_mask);
      return __cbrt_impl::refine<F>(x, ieee::from_bits<F>(seed));
    } else if constexpr ( sizeof(F) < 4 ) {
      return F(cbrt(f32(x)));
    } else {
#if defined(__micron_arch_wasm_any)
      return micron::wasm::math::cbrt(x);
#else
      // reduce extended inputs by exact powers of eight before taking a double precision seed
      if ( x == F(0) ) return x;
      F m = x < F(0) ? -x : x;
      F scale = x < F(0) ? F(-1) : F(1);
      for ( int i = 0; i < 16 && m > F(0x1p1020); ++i ) {
        m *= F(0x1p-1020);
        scale *= F(0x1p340);
      }
      for ( int i = 0; i < 16 && m < F(0x1p-1020); ++i ) {
        m *= F(0x1p1020);
        scale *= F(0x1p-340);
      }
      if ( !ieee::is_finite(f64(m)) ) return x;
      const F a = F(__cbrt_impl::normal(f64(m)));
      const F cube = a * a * a;
      return scale * (a + a * ((m - cube) / (F(2) * cube + m)));
#endif
    }
  }

  template<ieee754_floating F>
  [[nodiscard]] inline constexpr F
  hypot(F a, F b) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::hypot(a, b);
#endif
    if ( ieee::is_inf(a) || ieee::is_inf(b) ) return ieee::inf_v<F>(0);
    if ( ieee::is_nan(a) || ieee::is_nan(b) ) return ieee::qnan_v<F>();
    a = manip::fabs(a);
    b = manip::fabs(b);
    if ( a == F(0) ) return b;
    if ( b == F(0) ) return a;

    F m = (a > b) ? a : b;
    int e = manip::ilogb<F>(m);
    if constexpr ( sizeof(F) == 8 ) {
      F sa = manip::ldexp<F>(a, -e);
      F sb = manip::ldexp<F>(b, -e);
      auto a2 = dd::two_prod(f64(sa), f64(sa));
      auto b2 = dd::two_prod(f64(sb), f64(sb));
      auto s = dd::add(a2, b2);
      F root = F(hw::sqrt_sd(f64(s.hi)));
      auto r2 = dd::two_prod(f64(root), f64(root));
      f64 resid_hi = (s.hi - r2.hi) - r2.lo + s.lo;
      F corr = F(resid_hi / (f64(2) * f64(root)));
      root = F(root + corr);
      return manip::ldexp<F>(root, e);
    } else {
      F sa = manip::ldexp<F>(a, -e);
      F sb = manip::ldexp<F>(b, -e);
      F s = sa * sa + sb * sb;
      return manip::ldexp<F>(F(hw::sqrt<F>(s)), e);
    }
  }

  };      // namespace sqrt_ns
  };      // namespace mkbits
  };      // namespace math
};      // namespace micron

__micron_pop_options
