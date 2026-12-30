//  copyright since 2024 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file
#pragma once

#include "bits/exp.hpp"
#include "bits/hyp.hpp"
#include "bits/log.hpp"
#include "bits/trig.hpp"

#if defined(__micron_compiler_clang) && defined(__micron_fast_math) && !defined(__micron_arch_wasm_any) && !defined(__micron_arch_arm32)
#pragma float_control(push)
#pragma float_control(precise, on)
#endif

__micron_push_options __micron_optimize_no_fast_math namespace micron::math
{
  namespace __quick
  {
  template<typename F>
  concept real = ieee754_floating<F> && (sizeof(F) == 4 || sizeof(F) == 8);

  template<real F> inline constexpr F bias = sizeof(F) == 4 ? F(0x1.8p23) : F(0x1.8p52);
  template<real F> inline constexpr F half_pi = F(0x1.921fb54442d18p0);

  template<real F>
  [[nodiscard, gnu::always_inline]] constexpr bool
  outside(F x, F bound) noexcept
  {
    return (ieee::to_bits(x) & ~ieee::traits<F>::sign_mask) > ieee::to_bits(bound);
  }

  template<real F>
  [[nodiscard, gnu::always_inline]] constexpr F
  shifted(F x) noexcept
  {
#if defined(__micron_fast_math)
    // NOTE: keep the biased sum opaque across inlined fast math loops
    if consteval {
      return x + bias<F>;
    } else {
#if defined(__micron_x86_sse2)
      F n = x + bias<F>;
      __asm__("" : "+x"(n));
      return n;
#else
      volatile F n = x + bias<F>;
      return n;
#endif
    }
#else
    return x + bias<F>;
#endif
  }

  template<real F>
  [[nodiscard, gnu::always_inline]] constexpr F
  unshift(F n) noexcept
  {
    // NOTE: keep both sides of the rounding step separate under reassociation
#if defined(__micron_fast_math)
    return hw::fp_barrier(n - bias<F>);
#else
    return n - bias<F>;
#endif
  }

  template<bool Cosine, real F>
  [[nodiscard, gnu::always_inline]] constexpr F
  wave(F x) noexcept
  {
    // NOTE: the low bit of the biased integer selects the sign of the half wave
    F t = x * F(0x1.45f306dc9c883p-2);
    F n = shifted(t);
    F r = t - unshift(n);
    if constexpr ( Cosine ) r = F(0.5) - mkbits::manip::fabs(r);
    F z = r * r;
    F a = F(3.141592653589793) - z * F(5.167559375300424);
    F b = F(2.5446275212905816) - z * F(0.5594899101023048);
    F y = r * (a + z * z * b);
    return ieee::from_bits<F>(ieee::to_bits(y) ^ (ieee::to_bits(n) << (ieee::traits<F>::bits - 1)));
  }

  template<bool Batch, real F>
  [[nodiscard, gnu::always_inline]] constexpr F
  root(F x) noexcept
  {
#if defined(__micron_arch_wasm_any) || (defined(__micron_compiler_gcc) && defined(__micron_arch_amd64) && defined(__micron_x86_sse2)) \
    || (defined(__micron_compiler_gcc) && defined(__micron_arch_arm64) && defined(__micron_arm_neon))
    if constexpr ( Batch ) {
      // NOTE: expose a nonnegative argument so vector sqrt needs no scalar error path
      if constexpr ( sizeof(F) == 4 ) return F(__builtin_sqrtf(__builtin_fabsf(x)));
      return F(__builtin_sqrt(__builtin_fabs(x)));
    }
#endif
    return hw::sqrt(x);
  }

  template<bool Batch, real F>
  [[nodiscard, gnu::always_inline]] constexpr F
  acos_positive(F x) noexcept
  {
    // NOTE: remove the square root singularity before fitting on the unit interval
    F p = F(-0.005564151730265178) * x + F(0.022274928793391255);
    F q = F(-0.047354846086013314) * x + F(0.08865082015543327);
    F r = F(-0.21459399998979473) * x + half_pi<F>;
    F z = x * x;
    return root<Batch>(F(1) - x) * (r + z * (q + z * p));
  }

  template<bool Cosine, bool Batch, real F>
  [[nodiscard, gnu::always_inline]] constexpr F
  inverse(F x) noexcept
  {
    F y = acos_positive<Batch>(mkbits::manip::fabs(x));
    if constexpr ( Cosine && Batch ) {
      // NOTE: select the quadrant with a sign mask to keep the square root loop vectorized
      using U = typename ieee::traits<F>::uint_type;
      U mask = U(0) - (ieee::to_bits(x) >> (ieee::traits<F>::bits - 1));
      return ieee::from_bits<F>(mask & ieee::to_bits(F(0x1.921fb54442d18p1))) + mkbits::manip::copysign(y, x);
    }
    if constexpr ( Cosine ) return x < 0 ? F(0x1.921fb54442d18p1) - y : y;
    return mkbits::manip::copysign(half_pi<F> - y, x);
  }

  template<bool Batch, real F>
  [[nodiscard, gnu::always_inline]] constexpr F
  arctan(F x) noexcept
  {
    F a = mkbits::manip::fabs(x);
    using U = typename ieee::traits<F>::uint_type;
    const U mask = U(0) - U(ieee::to_bits(a) > ieee::to_bits(F(1)));
    F t;
    if constexpr ( Batch ) {
      // NOTE: exchange numerator and denominator without a divergent division
      const U flip = (ieee::to_bits(a) ^ ieee::to_bits(F(1))) & mask;
      t = ieee::from_bits<F>(ieee::to_bits(a) ^ flip) / ieee::from_bits<F>(ieee::to_bits(F(1)) ^ flip);
    } else {
      t = (a > F(1) ? F(1) : a) / (a > F(1) ? a : F(1));
    }
    F z = t * t;
    F p = F(0.010578669797601697) * z - F(0.04486639146807039);
    F q = F(0.09229299576673529) * z - F(0.13896125735900228);
    F r = F(0.19968549756215995) * z - F(0.3333290166825491);
    F w = z * z;
    F y = t + (t * z) * (r + w * (q + w * p));
    if constexpr ( Batch ) {
      F delta = ieee::from_bits<F>(ieee::to_bits(y) ^ (mask & ieee::traits<F>::sign_mask));
      return mkbits::manip::copysign(ieee::from_bits<F>(mask & ieee::to_bits(half_pi<F>)) + delta, x);
    }
    return mkbits::manip::copysign(a > F(1) ? half_pi<F> - y : y, x);
  }

  template<real F>
  [[nodiscard, gnu::always_inline]] constexpr F
  power(F x) noexcept
  {
    using T = ieee::traits<F>;
    using U = typename T::uint_type;
    // NOTE: reuse the low mantissa bits of the biased sum to construct the scale
    F n = shifted(x);
    F t = x - unshift(n);
    F scale = ieee::from_bits<F>(U(ieee::to_bits(n) + T::exp_bias) << T::mant_bits);
    F p = F(0.0013381302537320797) * t + F(0.009666368515385448);
    F q = F(0.05550381013796457) * t + F(0.2402234903802036);
    F r = F(0.6931471805599453) * t + F(1);
    F t2 = t * t;
    return scale * (r + t2 * (q + t2 * p));
  }

  template<real F>
  [[nodiscard, gnu::always_inline]] constexpr F
  exp_core(F x) noexcept
  {
    return power(x * F(0x1.71547652b82fep0));
  }

  template<real F>
  [[nodiscard, gnu::always_inline]] constexpr F
  log_core(F x) noexcept
  {
    using T = ieee::traits<F>;
    using U = typename T::uint_type;
    using S = micron::make_signed_t<U>;
    // NOTE: center the significand around unity and reconstruct the exponent without division
    U bits = ieee::to_bits(x);
    U e = (bits - ieee::to_bits(F(0x1.6a09e667f3bcdp-1))) & ~T::mant_mask;
    F k = unshift(ieee::from_bits<F>(ieee::to_bits(bias<F>) + U(S(e) >> T::mant_bits)));
    F t = ieee::from_bits<F>(bits - e) - F(1);
    F p = F(0.16818659110749742) * t - F(0.26796387051589704);
    F q = F(0.29611955722185523) * t - F(0.3595244554631842);
    F r = F(0.4806131254729207) * t - F(0.7213601785760351);
    F z = t * t;
    return k + t * (F(1.442696523046545) + t * (r + z * (q + z * p)));
  }

  template<real F>
  [[nodiscard, gnu::always_inline]] constexpr bool
  log_slow(F x) noexcept
  {
    using T = ieee::traits<F>;
    return ieee::to_bits(x) - T::implicit_one >= T::exp_mask - T::implicit_one;
  }

  template<bool Odd, real F>
  [[nodiscard, gnu::always_inline]] constexpr F
  hyperbolic(F x) noexcept
  {
    F e = exp_core(mkbits::manip::fabs(x));
    if constexpr ( Odd ) return mkbits::manip::copysign(F(0.5) * (e - F(1) / e), x);
    return F(0.5) * (e + F(1) / e);
  }

  template<real F>
  [[nodiscard, gnu::always_inline]] constexpr F
  hyperbolic_tangent(F x) noexcept
  {
    F a = mkbits::manip::fabs(x);
    F e = exp_core(a + a);
    return mkbits::manip::copysign((e - F(1)) / (e + F(1)), x);
  }

  template<real F>
  [[nodiscard, gnu::always_inline]] constexpr f64
  tangent_argument(F x) noexcept
  {
    const f64 t = f64(x) * 0x1.45f306dc9c883p-2;
    return t - unshift(shifted(t));
  }

  [[nodiscard, gnu::always_inline]] constexpr f64
  tangent(f64 r) noexcept
  {
    // NOTE: factor out both poles to keep the residual polynomial smooth
    const f64 z = r * r;
    const f64 a = 0.7853990275437222 - z * 0.5578464943731533;
    const f64 b = 0.13260564699366398 + z * 0.06584369246183898;
    return r * (a - z * z * b) / (0.25 - z);
  }

  template<real F> inline constexpr F angle_limit = sizeof(F) == 4 ? F(64) : F(0x1p20);
  template<real F> inline constexpr F exp_limit = sizeof(F) == 4 ? F(87) : F(708);

  template<real F, typename Check, typename Fast, typename Scalar>
  constexpr void
  map(const F *in, F *out, usize count, Check slow, Fast fast, Scalar scalar) noexcept
  {
    // NOTE: hoist exceptional lanes out of the vectorizable loop and keep the tail scalar
    if consteval {
      for ( usize i = 0; i < count; ++i ) out[i] = scalar(in[i]);
      return;
    }
    constexpr usize block = 32;
    while ( count >= block ) {
      unsigned bad = 0;
      for ( usize i = 0; i < block; ++i ) bad |= slow(in[i]);
      if ( !bad ) [[likely]] {
        for ( usize i = 0; i < block; ++i ) out[i] = fast(in[i]);
      } else {
        for ( usize i = 0; i < block; ++i ) out[i] = scalar(in[i]);
      }
      in += block;
      out += block;
      count -= block;
    }
    for ( usize i = 0; i < count; ++i ) out[i] = scalar(in[i]);
  }
  }

  // NOTE: throughput compares each overload with the previous scalar kernel on haswell
  // NOTE: scaled error divides absolute error by the larger of one and the reference magnitude
  // NOTE: figures describe the seeded benchmark ranges and exclude guarantees for other inputs

  // NOTE: about 310 percent for f32 and 300 percent for f64 with under 4 ppm scaled error
  template<__quick::real F> [[nodiscard, gnu::always_inline]] constexpr F quick_sin(F x) noexcept
  {
    if ( __quick::outside(x, __quick::angle_limit<F>) ) [[unlikely]]
      return mkbits::trig_ns::sin(x);
    return __quick::wave<false>(x);
  }

  // NOTE: about 250 percent for f32 and 240 percent for f64 with under 4 ppm scaled error
  template<__quick::real F> [[nodiscard, gnu::always_inline]] constexpr F quick_cos(F x) noexcept
  {
    if ( __quick::outside(x, __quick::angle_limit<F>) ) [[unlikely]]
      return mkbits::trig_ns::cos(x);
    return __quick::wave<true>(x);
  }

  // NOTE: about 260 percent for f32 and 300 percent for f64 with under 2 ppm scaled error
  template<__quick::real F> [[nodiscard, gnu::always_inline]] constexpr F quick_tan(F x) noexcept
  {
    if ( __quick::outside(x, F(0x1p16)) ) [[unlikely]]
      return mkbits::trig_ns::tan(x);
    const f64 r = __quick::tangent_argument(x);
    if ( r * r > 0.24999 ) [[unlikely]]
      return mkbits::trig_ns::tan(x);
    return F(__quick::tangent(r));
  }

  // NOTE: about 340 percent for f32 and 270 percent for f64 with under 3 ppm scaled error
  template<__quick::real F> [[nodiscard, gnu::always_inline]] constexpr F quick_asin(F x) noexcept
  {
    if ( __quick::outside(x, F(1)) ) [[unlikely]]
      return ieee::qnan_v<F>();
    return __quick::inverse<false, false>(x);
  }

  // NOTE: about 450 percent for f32 and 350 percent for f64 with under 3 ppm scaled error
  template<__quick::real F> [[nodiscard, gnu::always_inline]] constexpr F quick_acos(F x) noexcept
  {
    if ( __quick::outside(x, F(1)) ) [[unlikely]]
      return ieee::qnan_v<F>();
    return __quick::inverse<true, false>(x);
  }

  // NOTE: about 260 percent for f32 and 220 percent for f64 with under 3 ppm scaled error
  template<__quick::real F> [[nodiscard, gnu::always_inline]] constexpr F quick_atan(F x) noexcept
  {
    if ( !ieee::is_finite(x) ) [[unlikely]] return ieee::is_nan(x) ? x : mkbits::manip::copysign(__quick::half_pi<F>, x);
    return __quick::arctan<false>(x);
  }

  // NOTE: about 740 percent for f32 and 410 percent for f64 with under 1 ppm scaled error
  template<__quick::real F> [[nodiscard, gnu::always_inline]] constexpr F quick_exp2(F x) noexcept
  {
    if ( __quick::outside(x, F(ieee::traits<F>::exp_bias - 1)) ) [[unlikely]]
      return mkbits::exp_ns::exp2(x);
    return __quick::power(x);
  }

  // NOTE: about 370 percent for f32 and 430 percent for f64 with under 1 ppm scaled error
  template<__quick::real F> [[nodiscard, gnu::always_inline]] constexpr F quick_exp(F x) noexcept
  {
    if ( __quick::outside(x, __quick::exp_limit<F>) ) [[unlikely]]
      return mkbits::exp_ns::exp(x);
    return __quick::exp_core(x);
  }

  // NOTE: about 410 percent for f32 and 470 percent for f64 with under 1 ppm scaled error
  template<__quick::real F> [[nodiscard, gnu::always_inline]] constexpr F quick_log2(F x) noexcept
  {
    if ( __quick::log_slow(x) ) [[unlikely]]
      return mkbits::log_ns::log2(x);
    return __quick::log_core(x);
  }

  // NOTE: about 230 percent for f32 and 300 percent for f64 with under 1 ppm scaled error
  template<__quick::real F> [[nodiscard, gnu::always_inline]] constexpr F quick_log(F x) noexcept
  {
    if ( __quick::log_slow(x) ) [[unlikely]]
      return mkbits::log_ns::log(x);
    return __quick::log_core(x) * F(0x1.62e42fefa39efp-1);
  }

  // NOTE: about 360 percent for f32 and 270 percent for f64 with under 1 ppm scaled error
  template<__quick::real F> [[nodiscard, gnu::always_inline]] constexpr F quick_sinh(F x) noexcept
  {
    if ( __quick::outside(x, __quick::exp_limit<F>) ) [[unlikely]]
      return mkbits::hyp_ns::sinh(x);
    return __quick::hyperbolic<true>(x);
  }

  // NOTE: about 360 percent for f32 and 300 percent for f64 with under 1 ppm scaled error
  template<__quick::real F> [[nodiscard, gnu::always_inline]] constexpr F quick_cosh(F x) noexcept
  {
    if ( __quick::outside(x, __quick::exp_limit<F>) ) [[unlikely]]
      return mkbits::hyp_ns::cosh(x);
    return __quick::hyperbolic<false>(x);
  }

  // NOTE: about 380 percent for f32 and 320 percent for f64 with under 1 ppm scaled error
  template<__quick::real F> [[nodiscard, gnu::always_inline]] constexpr F quick_tanh(F x) noexcept
  {
    F a = mkbits::manip::fabs(x);
    if ( a > F(9) ) return mkbits::manip::copysign(F(1), x);
    return __quick::hyperbolic_tangent(x);
  }

  // NOTE: array rates use blocks of one thousand twenty four inputs
  // NOTE: the input and output ranges must be identical or disjoint

  // NOTE: about 26x for f32 and 13x for f64 with under 4 ppm scaled error
  template<__quick::real F> constexpr void quick_sin(const F *in, F *out, usize count) noexcept
  {
    __quick::map(
        in, out, count, [](F x) { return __quick::outside(x, __quick::angle_limit<F>); }, [](F x) { return __quick::wave<false>(x); },
        [](F x) { return quick_sin(x); });
  }

  // NOTE: about 22x for f32 and 11x for f64 with under 4 ppm scaled error
  template<__quick::real F> constexpr void quick_cos(const F *in, F *out, usize count) noexcept
  {
    __quick::map(
        in, out, count, [](F x) { return __quick::outside(x, __quick::angle_limit<F>); }, [](F x) { return __quick::wave<true>(x); },
        [](F x) { return quick_cos(x); });
  }

  // NOTE: about 6x for f32 and 6x for f64 with under 2 ppm scaled error
  template<__quick::real F> constexpr void quick_tan(const F *in, F *out, usize count) noexcept
  {
    __quick::map(
        in, out, count,
        [](F x) {
          return unsigned(__quick::outside(x, F(0x1p16))) | unsigned(mkbits::manip::fabs(__quick::tangent_argument(x)) > 0.499989);
        },
        [](F x) { return F(__quick::tangent(__quick::tangent_argument(x))); }, [](F x) { return quick_tan(x); });
  }

  // NOTE: about 19x for f32 and 5x for f64 with under 3 ppm scaled error
  template<__quick::real F> constexpr void quick_asin(const F *in, F *out, usize count) noexcept
  {
    __quick::map(
        in, out, count, [](F x) { return __quick::outside(x, F(1)); }, [](F x) { return __quick::inverse<false, true>(x); },
        [](F x) { return quick_asin(x); });
  }

  // NOTE: about 20x for f32 and 6x for f64 with under 3 ppm scaled error
  template<__quick::real F> constexpr void quick_acos(const F *in, F *out, usize count) noexcept
  {
    __quick::map(
        in, out, count, [](F x) { return __quick::outside(x, F(1)); }, [](F x) { return __quick::inverse<true, true>(x); },
        [](F x) { return quick_acos(x); });
  }

  // NOTE: about 14x for f32 and 5x for f64 with under 3 ppm scaled error
  template<__quick::real F> constexpr void quick_atan(const F *in, F *out, usize count) noexcept
  {
    __quick::map(
        in, out, count, [](F x) { return !ieee::is_finite(x); }, [](F x) { return __quick::arctan<true>(x); },
        [](F x) { return quick_atan(x); });
  }

  // NOTE: about 25x for f32 and 14x for f64 with under 1 ppm scaled error
  template<__quick::real F> constexpr void quick_exp(const F *in, F *out, usize count) noexcept
  {
    __quick::map(
        in, out, count, [](F x) { return __quick::outside(x, __quick::exp_limit<F>); }, [](F x) { return __quick::exp_core(x); },
        [](F x) { return quick_exp(x); });
  }

  // NOTE: about 53x for f32 and 14x for f64 with under 1 ppm scaled error
  template<__quick::real F> constexpr void quick_exp2(const F *in, F *out, usize count) noexcept
  {
    __quick::map(
        in, out, count, [](F x) { return __quick::outside(x, F(ieee::traits<F>::exp_bias - 1)); }, [](F x) { return __quick::power(x); },
        [](F x) { return quick_exp2(x); });
  }

  // NOTE: about 14x for f32 and 11x for f64 with under 1 ppm scaled error
  template<__quick::real F> constexpr void quick_log(const F *in, F *out, usize count) noexcept
  {
    __quick::map(
        in, out, count, [](F x) { return __quick::log_slow(x); }, [](F x) { return __quick::log_core(x) * F(0x1.62e42fefa39efp-1); },
        [](F x) { return quick_log(x); });
  }

  // NOTE: about 31x for f32 and 16x for f64 with under 1 ppm scaled error
  template<__quick::real F> constexpr void quick_log2(const F *in, F *out, usize count) noexcept
  {
    __quick::map(
        in, out, count, [](F x) { return __quick::log_slow(x); }, [](F x) { return __quick::log_core(x); },
        [](F x) { return quick_log2(x); });
  }

  // NOTE: about 17x for f32 and 8x for f64 with under 1 ppm scaled error
  template<__quick::real F> constexpr void quick_sinh(const F *in, F *out, usize count) noexcept
  {
    __quick::map(
        in, out, count, [](F x) { return __quick::outside(x, __quick::exp_limit<F>); }, [](F x) { return __quick::hyperbolic<true>(x); },
        [](F x) { return quick_sinh(x); });
  }

  // NOTE: about 21x for f32 and 8x for f64 with under 1 ppm scaled error
  template<__quick::real F> constexpr void quick_cosh(const F *in, F *out, usize count) noexcept
  {
    __quick::map(
        in, out, count, [](F x) { return __quick::outside(x, __quick::exp_limit<F>); }, [](F x) { return __quick::hyperbolic<false>(x); },
        [](F x) { return quick_cosh(x); });
  }

  // NOTE: about 23x for f32 and 9x for f64 with under 1 ppm scaled error
  template<__quick::real F> constexpr void quick_tanh(const F *in, F *out, usize count) noexcept
  {
    __quick::map(
        in, out, count, [](F x) { return __quick::outside(x, F(9)); }, [](F x) { return __quick::hyperbolic_tangent(x); },
        [](F x) { return quick_tanh(x); });
  }
}
__micron_pop_options

#if defined(__micron_compiler_clang) && defined(__micron_fast_math) && !defined(__micron_arch_wasm_any) && !defined(__micron_arch_arm32)
#pragma float_control(pop)
#endif
