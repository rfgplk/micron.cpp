//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// NOTE: reduce by pi for single precision and by half pi for double precision

#include "../../bits.hpp"
#include "../../bits/__int128.hpp"
#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../__asm/hw.hpp"
#include "../bits.hpp"
#include "../constants.hpp"
#include "../dd64.hpp"
#include "../ieee.hpp"
#include "coeff/atan_f64.hpp"
#include "coeff/sin_f32.hpp"
#include "coeff/sin_f64.hpp"
#include "manip.hpp"
#include "round.hpp"
#include "sqrt.hpp"

#if defined(__micron_arch_wasm_any)
#include "../../bits/wasm/math/extended.hpp"
#endif
// NOTE: we __must__ disable fast-math and associated opts since reordering/collapsing fp operations will yield *wrong* results
#if defined(__micron_compiler_clang) && defined(__micron_fast_math) && !defined(__micron_arch_wasm_any) && !defined(__micron_arch_arm32)
#pragma float_control(push)
#pragma float_control(precise, on)
#endif

__micron_push_options __micron_optimize_no_fast_math namespace micron
{
  namespace math
  {
  namespace mkbits
  {
  namespace trig_ns
  {

  // range reductions

  namespace __rr
  {

  inline constexpr f64 pio2_hi = 0x1.921fb54400000p+0;
  inline constexpr f64 pio2_mid = 0x1.0b4611a626000p-34;
  inline constexpr f64 pio2_lo = 0x1.9880000000000p-77;
  inline constexpr f64 inv_pio2 = 0x1.45f306dc9c883p-1;

  // cody waite reduction: r = x - N * pi/2
  [[nodiscard, gnu::always_inline]] inline constexpr int
  cody_waite(f64 x, f64 *r) noexcept
  {
    // N = round(x * 2/pi)
    f64 fN = round_ns::rint<f64>(x * inv_pio2);
    i64 N = i64(fN);
    f64 t = x - fN * pio2_hi;
    t = t - fN * pio2_mid;
    t = t - fN * pio2_lo;
    *r = t;
    return int(N & 3);
  }

  // payne hanek pi/2 reductions
  // = mantissa * 2^(ex-52)

  namespace __paynehanek
  {

  inline constexpr u32 ipio2[66] = {
    0xA2F983u, 0x6E4E44u, 0x1529FCu, 0x2757D1u, 0xF534DDu, 0xC0DB62u, 0x95993Cu, 0x439041u, 0xFE5163u, 0xABDEBBu, 0xC561B7u,
    0x246E3Au, 0x424DD2u, 0xE00649u, 0x2EEA09u, 0xD1921Cu, 0xFE1DEBu, 0x1CB129u, 0xA73EE8u, 0x8235F5u, 0x2EBB44u, 0x84E99Cu,
    0x7026B4u, 0x5F7E41u, 0x3991D6u, 0x398353u, 0x39F49Cu, 0x845F8Bu, 0xBDF928u, 0x3B1FF8u, 0x97FFDEu, 0x05980Fu, 0xEF2F11u,
    0x8B5A0Au, 0x6D1F6Du, 0x367ECFu, 0x27CB09u, 0xB74F46u, 0x3F669Eu, 0x5FEA2Du, 0x7527BAu, 0xC7EBE5u, 0xF17B3Du, 0x0739F7u,
    0x8A5292u, 0xEA6BFBu, 0x5FB11Fu, 0x8D5D08u, 0x560330u, 0x46FC7Bu, 0x6BABF0u, 0xCFBC20u, 0x9AF436u, 0x1DA9E3u, 0x91615Eu,
    0xE61B08u, 0x659985u, 0x5F14A0u, 0x68408Du, 0xFFD880u, 0x4D7327u, 0x310606u, 0x1556CAu, 0x73A8C9u, 0x60E27Bu, 0xC08C6Bu,
  };

  [[nodiscard, gnu::noinline]] inline constexpr int
  payne_hanek(f64 x, f64 *r) noexcept
  {
    using TR = ieee::traits<f64>;
    using u128 = uint128_t;

    const u64 b = ieee::to_bits(x);
    const bool neg = (b & TR::sign_mask) != 0;
    const u64 m = (b & TR::mant_mask) | TR::implicit_one;
    const int e = int((b & TR::exp_mask) >> TR::mant_bits) - TR::exp_bias;

    // NOTE: acc bit J represents weight 2^(J-120) of x*2/pi; bits 120-121 hold q (mod 4); bits 0..119 hold the fractional part
    const int idx_start = (e >= 83) ? ((e - 83 + 23) / 24) : 0;
    const int shift_max = e + 44 - 24 * idx_start;

    u128 acc = u128{ 0 };
    for ( int k = 0; k < 9; ++k ) {
      const int idx = idx_start + k;
      if ( idx >= 66 ) break;
      const u128 prod = u128{ m } * u128{ u64(ipio2[idx]) };      // up to 77-bit
      const int shift = shift_max - 24 * k;
      if ( shift >= 0 && shift < 128 ) {
        acc = acc + (prod << shift);
      } else if ( shift < 0 && shift > -77 ) {
        acc = acc + (prod >> (-shift));
      } else if ( shift <= -77 ) {
        break;      // entire prod below precision floor; further chunks also below
      }
      // shift >= 128 cannot happen: shift_max <= 127 by construction of idx_start
    }

    // bits 120 through 127 of acc hold the integer part
    const u64 acc_hi = u64(acc >> 64);
    const u32 int_part = u32(acc_hi >> 56);
    int q = int(int_part & 3u);

    // NOTE: center the fraction before conversion to avoid rounding almost integral quotients to one
    constexpr u128 unit = u128{ 1 } << 120;
    u128 frac = acc - (u128{ u64(int_part) } << 120);
    const bool above_half = frac >= (unit >> 1);
    if ( above_half ) {
      frac = unit - frac;
      q = (q + 1) & 3;
    }
    const f64 hi = f64(u64(frac >> 68)) * 0x1p-52;
    const f64 lo = f64(u64(frac >> 4)) * 0x1p-116;
    constexpr f64 half_pi = 0x1.921fb54442d18p+0;
    const f64 tail = hw::__madd_sd(hi, 0x1.1a62633145c07p-54, lo * half_pi);
    f64 t = hw::__madd_sd(hi, half_pi, tail);
    if ( above_half ) t = -t;

    if ( neg ) {
      q = (4 - q) & 3;
      t = -t;
    }
    *r = t;
    return q;
  }

  };      // namespace __paynehanek

  [[nodiscard, gnu::flatten]] inline constexpr int
  cody_waite_dd(f64 x, dd64 *r) noexcept
  {
    const f64 fN = round_ns::rint<f64>(x * inv_pio2);
    const i64 N = i64(fN);
    // NOTE: cody-waite needs x - N*C1 EXACT
    const dd64 p_hi = dd::two_prod(fN, pio2_hi);
    const dd64 p_mid = dd::two_prod(fN, pio2_mid);
    const dd64 p_lo = dd::two_prod(fN, pio2_lo);
    dd64 t = dd::sub(dd64{ x, 0.0 }, p_hi);
    t = dd::sub(t, p_mid);
    t = dd::sub(t, p_lo);
    *r = t;
    return int(N & 3);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr int
  reduce_pio2(f64 x, f64 *r) noexcept
  {
#if defined(__micron_x86_fma) || defined(__micron_arm_fma) || (defined(__micron_arch_arm64) && defined(__micron_arm_neon))
    constexpr bool fused = true;
#else
    constexpr bool fused = false;
#endif
    constexpr f64 limit = fused ? 0x1p33 : 0x1p20;
    if ( manip::fabs(x) >= limit ) [[unlikely]]
      return __paynehanek::payne_hanek(x, r);

    // NOTE: the low bits of the biased nearest integer give the quadrant without a floating point conversion
    constexpr f64 bias = 0x1.8p52;
    const f64 rounded = hw::fp_barrier(hw::__madd_sd(x, inv_pio2, bias));
    const f64 n = rounded - bias;
    if ( fused && !__builtin_is_constant_evaluated() ) {
      // NOTE: fused subtraction retains the low bits near poles beyond the exact product range
      const f64 a = hw::__madd_sd(n, -0x1.921fb54442d18p+0, x);
      const f64 b = hw::__madd_sd(n, -0x1.1a62633145c07p-54, a);
      *r = hw::__madd_sd(n, 0x1.f1976b7ed8fbcp-110, b);
    } else {
      // NOTE: the leading product is exact for twenty bit multipliers
      if ( manip::fabs(x) >= 0x1p20 ) return __paynehanek::payne_hanek(x, r);
      const f64 a = hw::fp_barrier(x - n * pio2_hi);
      const f64 b = a - n * 0x1.0b4611a626331p-34;
      if ( manip::fabs(b) < 0x1p-12 && n != 0 ) [[unlikely]] return __paynehanek::payne_hanek(x, r);
      *r = b;
    }
    return int(ieee::to_bits(rounded) & 3);
  }

  [[nodiscard, gnu::flatten]] inline constexpr int
  reduce_pio2_dd(f64 x, dd64 *r) noexcept
  {
    const f64 ax = manip::fabs(x);
    if ( ax < 0x1.0p33 ) return cody_waite_dd(x, r);
    f64 rf;
    const int q = __paynehanek::payne_hanek(x, &rf);
    *r = dd64{ rf, 0.0 };
    return q;
  }

  };      // namespace __rr

  [[nodiscard, gnu::flatten]] inline constexpr dd64
  ksin_dd_f64(dd64 r) noexcept
  {
    using namespace coeff::sin_f64_data;
    const dd64 z = dd::mul(r, r);
    const dd64 r3 = dd::mul(z, r);
    dd64 p{ S6, 0.0 };
    p = dd::add(dd::mul(p, z), S5);
    p = dd::add(dd::mul(p, z), S4);
    p = dd::add(dd::mul(p, z), S3);
    p = dd::add(dd::mul(p, z), S2);
    p = dd::add(dd::mul(p, z), S1);
    return dd::add(r, dd::mul(r3, p));
  }

  [[nodiscard, gnu::flatten]] inline constexpr dd64
  kcos_dd_f64(dd64 r) noexcept
  {
    using namespace coeff::sin_f64_data;
    const dd64 z = dd::mul(r, r);
    const dd64 z2 = dd::mul(z, z);
    const dd64 hz = dd::mul(z, dd64{ 0.5, 0.0 });
    dd64 p{ C6, 0.0 };
    p = dd::add(dd::mul(p, z), C5);
    p = dd::add(dd::mul(p, z), C4);
    p = dd::add(dd::mul(p, z), C3);
    p = dd::add(dd::mul(p, z), C2);
    p = dd::add(dd::mul(p, z), C1);
    const dd64 one_minus_hz = dd::sub(dd64{ 1.0, 0.0 }, hz);
    return dd::add(one_minus_hz, dd::mul(z2, p));
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  __wave(f64 r, int q) noexcept
  {
    using namespace coeff::sin_f64_data;
    using hw::__madd_sd;
    const f64 z = r * r;
    const f64 w = z * z;
    // NOTE: select the coefficient row and leading term together to avoid a branch on quadrant parity
    const int parity = q & 1;
    const u64 mask = u64(0) - u64(parity);
    const f64 base = ieee::from_bits<f64>((ieee::to_bits(r) & ~mask) | (ieee::to_bits(f64(1)) & mask));
    // NOTE: independent coefficient pairs feed two parallel chains of fused operations
    static constexpr f64 c[2][7] = { { S1, S2, S3, S4, S5, S6, 0.0 }, { -0.5, C1, C2, C3, C4, C5, C6 } };
    const auto &a = c[parity];
    const f64 lo = __madd_sd(w, __madd_sd(z, a[3], a[2]), __madd_sd(z, a[1], a[0]));
    const f64 hi = __madd_sd(w, a[6], __madd_sd(z, a[5], a[4]));
    const f64 p = __madd_sd(w * w, hi, lo);
    const f64 v = __madd_sd(z * base, p, base);
    return ieee::from_bits<f64>(ieee::to_bits(v) ^ (u64(q & 2) << 62));
  }

  // NOTE: deprecated kernels accept angles already reduced to the central quadrant
  [[deprecated("use micron::math::sincos with the original angle"), nodiscard, gnu::always_inline]] inline constexpr f64
  ksin_f64(f64 r) noexcept
  {
    return __wave(r, 0);
  }

  [[deprecated("use micron::math::sincos with the original angle"), nodiscard, gnu::always_inline]] inline constexpr f64
  kcos_f64(f64 r) noexcept
  {
    return __wave(r, 1);
  }

  template<bool Cosine>
  [[nodiscard, gnu::always_inline]] inline constexpr f64
  __single_wave(f64 x) noexcept
  {
    if ( !ieee::is_finite(x) ) [[unlikely]]
      return ieee::is_nan(x) ? x : ieee::qnan_v<f64>();
    if ( manip::fabs(x) < 0x1p-27 ) [[unlikely]]
      return Cosine ? 1.0 : x;
    f64 r;
    const int q = __rr::reduce_pio2(x, &r);
    return __wave(r, q + Cosine);
  }

  [[gnu::always_inline]] inline constexpr void
  __sincos(f64 x, f64 *s, f64 *c) noexcept
  {
    if ( !ieee::is_finite(x) ) [[unlikely]] {
      *s = *c = ieee::qnan_v<f64>();
      return;
    }
    if ( manip::fabs(x) < 0x1p-27 ) [[unlikely]] {
      *s = x;
      *c = 1.0;
      return;
    }
    f64 r;
    const int q = __rr::reduce_pio2(x, &r);
    const f64 a = __wave(r, 0);
    const f64 b = __wave(r, 1);
    // NOTE: odd quadrants exchange the results before the independent sign corrections
    const u64 mask = u64(0) - u64(q & 1);
    const u64 swap = (ieee::to_bits(a) ^ ieee::to_bits(b)) & mask;
    *s = ieee::from_bits<f64>(ieee::to_bits(a) ^ swap ^ (u64(q & 2) << 62));
    *c = ieee::from_bits<f64>(ieee::to_bits(b) ^ swap ^ (u64((q + 1) & 2) << 62));
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  __tan(f64 x) noexcept
  {
    if ( !ieee::is_finite(x) ) [[unlikely]] return ieee::qnan_v<f64>();
    if ( manip::fabs(x) < 0x1p-28 ) [[unlikely]] return x;
    f64 s, c;
    __sincos(x, &s, &c);
    return s / c;
  }

  template<bool Single>
  [[nodiscard, gnu::always_inline]] inline constexpr f64
  __asin_poly(f64 z) noexcept
  {
    // NOTE: chebyshev fits for the cubic remainder on the interval from zero to one quarter avoid a division
    using hw::__madd_sd;
    const f64 w = z * z;
    if constexpr ( Single ) {
      const f64 a = __madd_sd(z, 0x1.333430fcff28ep-4, 0x1.555554e435732p-3);
      const f64 b = __madd_sd(z, 0x1.fd8da2554dd34p-6, 0x1.6d5bb95f8e653p-5);
      const f64 c = __madd_sd(z, 0x1.13fed3dd245c1p-5, 0x1.18f91e79712c6p-6);
      return __madd_sd(w, __madd_sd(w, c, b), a);
    } else {
      const f64 a = __madd_sd(z, 0x1.3333333333388p-4, 0x1.5555555555555p-3);
      const f64 b = __madd_sd(z, 0x1.f1c71c7a52ba3p-6, 0x1.6db6db6dac1e0p-5);
      const f64 c = __madd_sd(z, 0x1.1c4efce23019fp-6, 0x1.6e8ba123e494cp-6);
      const f64 d = __madd_sd(z, 0x1.7b027ee1dd585p-7, 0x1.c990ad3d8fdcap-7);
      const f64 e = __madd_sd(z, 0x1.31622469ce5adp-7, 0x1.3b49de7121487p-7);
      const f64 f = __madd_sd(z, 0x1.406192d124629p-6, 0x1.8f193743418ffp-9);
      const f64 g = __madd_sd(z, 0x1.e529c6fce9bb4p-6, -0x1.3b416bb7d9257p-6);
      const f64 v = w * w;
      const f64 lo = __madd_sd(v, __madd_sd(w, d, c), __madd_sd(w, b, a));
      const f64 hi = __madd_sd(v, g, __madd_sd(w, f, e));
      return __madd_sd(v * v, hi, lo);
    }
  }

  template<bool Cosine, typename F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  __arc(F x) noexcept
  {
    constexpr bool single = sizeof(F) == sizeof(f32);
    constexpr f64 hi = 0x1.921fb54442d18p+0;
    constexpr f64 lo = 0x1.1a62633145c07p-54;
    const f64 a = manip::fabs(x);
    if ( ieee::is_nan(x) || a > 1.0 ) [[unlikely]]
      return ieee::is_nan(x) ? x : ieee::qnan_v<F>();
    if constexpr ( !Cosine ) {
      if ( a < 0x1p-28 ) [[unlikely]] return x;
    }
    if ( a < 0.5 ) {
      const f64 z = a * a;
      const f64 p = __asin_poly<single>(z);
      if constexpr ( Cosine )
        return F((hi - x) - hw::__madd_sd(z * x, p, -lo));
      else
        return F(hw::__madd_sd(z * x, p, x));
    }

    // NOTE: start the square root alongside the polynomial in the same squared half angle
    const f64 z = 0.5 - 0.5 * a;
    const f64 s = 2.0 * hw::sqrt_sd(z);
    const f64 p = __asin_poly<single>(z);
    if constexpr ( Cosine ) {
      if ( manip::signbit(x) ) return F((2.0 * hi - s) - hw::__madd_sd(s * z, p, -2.0 * lo));
      return F(hw::__madd_sd(s * z, p, s));
    } else {
      return manip::copysign(F((hi - s) - hw::__madd_sd(s * z, p, -lo)), x);
    }
  }

  template<bool Single>
  [[nodiscard, gnu::always_inline]] inline constexpr f64
  __atan_poly(f64 t) noexcept
  {
    using namespace coeff::atan_f64_data;
    using hw::__madd_sd;
    const f64 z = t * t;
    const f64 w = z * z;
    if constexpr ( Single ) {
      const f64 a = __madd_sd(z, 0x1.99997b13bead1p-3, -0x1.5555554c0aef3p-2);
      const f64 b = __madd_sd(z, 0x1.c57bad2e925f0p-4, -0x1.248a173238684p-3);
      const f64 c = __madd_sd(z, 0x1.9d8b2344d1c3cp-5, -0x1.614448bd30a84p-4);
      return __madd_sd(t * z, __madd_sd(w, __madd_sd(w, c, b), a), t);
    } else {
      const f64 a = __madd_sd(z, aT[1], aT[0]);
      const f64 b = __madd_sd(z, aT[3], aT[2]);
      const f64 c = __madd_sd(z, aT[5], aT[4]);
      const f64 d = __madd_sd(z, aT[7], aT[6]);
      const f64 e = __madd_sd(z, aT[9], aT[8]);
      const f64 v = w * w;
      const f64 lo = __madd_sd(v, __madd_sd(w, d, c), __madd_sd(w, b, a));
      const f64 hi = __madd_sd(w, aT[10], e);
      return __madd_sd(-t * z, __madd_sd(v * v, hi, lo), t);
    }
  }

  template<bool Single>
  [[nodiscard, gnu::always_inline]] inline constexpr f64
  __atan_unit(f64 t) noexcept
  {
    // NOTE: fit the cubic remainder over the full octant to avoid a second coordinate transformation
    // NOTE: combine adjacent pairs first so independent fused operations can issue together
    using hw::__madd_sd;
    const f64 z = t * t;
    const f64 w = z * z;
    const f64 v = w * w;
    const f64 u = v * v;
    if constexpr ( Single ) {
      const f64 p0_0 = __madd_sd(z, 0x1.999955947a191p-3, -0x1.55555529fed15p-2);
      const f64 p0_1 = __madd_sd(z, 0x1.c62cd9aa62ae5p-4, -0x1.2489515c587b6p-3);
      const f64 p0_2 = __madd_sd(z, 0x1.2006f71525126p-4, -0x1.6dd8fdf061e31p-4);
      const f64 p0_3 = __madd_sd(z, 0x1.aefb2bdf4b25ap-6, -0x1.9115a3d155a2fp-5);
      const f64 p0_4 = __madd_sd(z, 0x1.86406cc5c4982p-10, -0x1.2ba6b6e0bd288p-7);
      const f64 p1_0 = __madd_sd(w, p0_1, p0_0);
      const f64 p1_1 = __madd_sd(w, p0_3, p0_2);
      const f64 p2_0 = __madd_sd(v, p1_1, p1_0);
      const f64 p3_0 = __madd_sd(u, p0_4, p2_0);
      return __madd_sd(t * z, p3_0, t);
    } else {
      const f64 s = u * u;
      const f64 p0_0 = __madd_sd(z, 0x1.9999999999620p-3, -0x1.5555555555555p-2);
      const f64 p0_1 = __madd_sd(z, 0x1.c71c71bb00a6cp-4, -0x1.24924924753ecp-3);
      const f64 p0_2 = __madd_sd(z, 0x1.3b1399d1dcdc7p-4, -0x1.745d15ee35819p-4);
      const f64 p0_3 = __madd_sd(z, 0x1.e1d0239d392a6p-5, -0x1.110fff599e4d2p-4);
      const f64 p0_4 = __madd_sd(z, 0x1.841dcf603a209p-5, -0x1.aebbb1647a168p-5);
      const f64 p0_5 = __madd_sd(z, 0x1.3328700bb8169p-5, -0x1.5d02278205cc7p-5);
      const f64 p0_6 = __madd_sd(z, 0x1.843f4bca23369p-6, -0x1.00390504e9f2fp-5);
      const f64 p0_7 = __madd_sd(z, 0x1.123baedb61abdp-7, -0x1.fd0e4de8fed90p-7);
      const f64 p0_8 = __madd_sd(z, 0x1.1325b2f8964bep-10, -0x1.ca3677db66678p-9);
      const f64 p0_9 = __madd_sd(z, 0x1.2f07811f9f6e9p-16, -0x1.a359b96a4eee4p-13);
      const f64 p1_0 = __madd_sd(w, p0_1, p0_0);
      const f64 p1_1 = __madd_sd(w, p0_3, p0_2);
      const f64 p1_2 = __madd_sd(w, p0_5, p0_4);
      const f64 p1_3 = __madd_sd(w, p0_7, p0_6);
      const f64 p1_4 = __madd_sd(w, p0_9, p0_8);
      const f64 p2_0 = __madd_sd(v, p1_1, p1_0);
      const f64 p2_1 = __madd_sd(v, p1_3, p1_2);
      const f64 p3_0 = __madd_sd(u, p2_1, p2_0);
      const f64 p4_0 = __madd_sd(s, p1_4, p3_0);
      return __madd_sd(t * z, p4_0, t);
    }
  }

  template<typename F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  __atan2(F y, F x) noexcept
  {
    constexpr bool single = sizeof(F) == sizeof(f32);
    constexpr f64 quarter = 0x1.921fb54442d18p-1;
    constexpr f64 tail = 0x1.1a62633145c07p-55;
    const bool left = manip::signbit(x);
    if ( !ieee::is_finite(x) || !ieee::is_finite(y) ) [[unlikely]] {
      if ( ieee::is_nan(x) || ieee::is_nan(y) ) return ieee::qnan_v<F>();
      if ( ieee::is_inf(y) && ieee::is_inf(x) ) return manip::copysign(F(left ? 3.0 * quarter : quarter), y);
      if ( ieee::is_inf(y) ) return manip::copysign(F(2.0 * quarter), y);
      return manip::copysign(F(left ? 4.0 * quarter : 0.0), y);
    }
    f64 ax = manip::fabs(x);
    f64 ay = manip::fabs(y);
#if defined(__micron_fast_math)
    using T = ieee::traits<F>;
    const auto bx = ieee::__classification_bits(x) & ~T::sign_mask;
    const auto by = ieee::__classification_bits(y) & ~T::sign_mask;
    if ( bx < T::implicit_one || by < T::implicit_one ) [[unlikely]] {
      // NOTE: scale both magnitudes together before the processor can flush subnormal inputs
      constexpr f64 scale = single ? 0x1p23 : 0x1p52;
      constexpr f64 unit = single ? 0x1p-126 : 0x1p-1022;
      ax = bx < T::implicit_one ? f64(bx) * unit : (ax >= 0x1p970 ? 0x1p1023 : ax * scale);
      ay = by < T::implicit_one ? f64(by) * unit : (ay >= 0x1p970 ? 0x1p1023 : ay * scale);
    }
#endif
    if ( ay == 0.0 ) [[unlikely]]
      return manip::copysign(F(left ? 4.0 * quarter : 0.0), y);
    const bool swap = ieee::to_bits(ay) > ieee::to_bits(ax);
    const f64 a = ax < ay ? ax : ay;
    const f64 b = ax < ay ? ay : ax;
    // NOTE: the smaller magnitude belongs in the numerator even for subnormal pairs
    const f64 t = a / b;
#if defined(__micron_fast_math)
    if ( !swap && !left && t < (single ? 0x1p-126 : 0x1p-1022) ) [[unlikely]] {
      // NOTE: reconstruct a tiny angle in units of the smallest subnormal before narrowing
      const f64 scaled = single ? (a * 0x1p149) / b : hw::fp_barrier(a * 0x1p1022) / hw::fp_barrier(b * 0x1p-52);
      const u64 bits = ieee::to_bits(hw::fp_barrier(scaled + 0x1p52)) - ieee::to_bits(f64(0x1p52));
      return manip::copysign(ieee::from_bits<F>(typename T::uint_type(bits)), y);
    }
#endif
    const f64 k = swap ? 2 : 4 * int(left);
    const f64 angle = __atan_unit<single>(t);
    const f64 delta = ieee::from_bits<f64>(ieee::to_bits(angle) ^ (u64(swap != left) << 63));
    return manip::copysign(F(k * quarter + hw::__madd_sd(k, tail, delta)), y);
  }

  template<typename F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  __atan(F x) noexcept
  {
    constexpr bool single = sizeof(F) == sizeof(f32);
    if ( ieee::is_nan(x) ) [[unlikely]]
      return x;
    const f64 a = manip::fabs(x);
    if ( a < 0x1p-28 ) [[unlikely]] return x;
    // NOTE: reciprocal reduction needs no coordinate swap and keeps the reduced argument below the tangent of an eighth pi
    if ( a > 0x1.3504f333f9de6p+1 ) {
      const f64 delta = __atan_poly<single>(-1.0 / a);
      return manip::copysign(F(0x1.921fb54442d18p+0 + (0x1.1a62633145c07p-54 + delta)), x);
    }
    if ( a < 0x1.a827999fcef32p-2 ) return manip::copysign(F(__atan_poly<single>(a)), x);
    const f64 delta = __atan_poly<single>((a - 1.0) / (a + 1.0));
    return manip::copysign(F(0x1.921fb54442d18p-1 + (0x1.1a62633145c07p-55 + delta)), x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  sin_f64(f64 x) noexcept
  {
    return __single_wave<false>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  cos_f64(f64 x) noexcept
  {
    return __single_wave<true>(x);
  }

  [[gnu::always_inline]] inline constexpr void
  sincos_f64(f64 x, f64 *s, f64 *c) noexcept
  {
    __sincos(x, s, c);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  tan_f64(f64 x) noexcept
  {
    return __tan(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  asin_f64(f64 x) noexcept
  {
    return __arc<false>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  acos_f64(f64 x) noexcept
  {
    return __arc<true>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  atan_f64(f64 x) noexcept
  {
    return __atan(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  atan2_f64(f64 y, f64 x) noexcept
  {
    return __atan2(y, x);
  }

  namespace __half_wave
  {
  inline constexpr f64 half_pi = 0x1.921fb54442d18p+0;
  inline constexpr f64 tail = 0x1.1a62633145c07p-54;
  inline constexpr u32 tiny = ieee::to_bits(f32(0x1p-13));
  inline constexpr u32 infinity = 0x7f800000u;
#if defined(__micron_hw_fma)
  inline constexpr bool fused = true;
#else
  inline constexpr bool fused = false;
#endif

  struct __angle {
    f64 r;
    u64 sign;
  };

  [[nodiscard, gnu::always_inline]] inline constexpr __angle
  __large(u32 bits) noexcept
  {
    // NOTE: each exponent selects one parity bit and sixty three fraction bits of the quotient by pi
    static constexpr auto table = [] {
      using __rr::__paynehanek::ipio2;
      struct __windows {
        u64 hi[108];
        u32 lo[108];
      } t{};
      for ( unsigned e = 20; e <= 127; ++e ) {
        const unsigned i = (e + 39) / 24;
        const unsigned k = (e + 39) % 24;
        u64 hi = (u64(ipio2[i - 2]) << 24) | ipio2[i - 1];
        if ( i >= 3 ) hi |= u64(ipio2[i - 3]) << 48;
        t.hi[e - 20] = (hi << k) | (ipio2[i] >> (24 - k));
        t.lo[e - 20] = ((ipio2[i] << k) | (ipio2[i + 1] >> (24 - k))) & 0xffffffu;
      }
      return t;
    }();
    // NOTE: twenty four guard bits cover the entire significand
    const u64 m = (bits & 0x7fffffu) | 0x800000u;
    const unsigned idx = ((bits >> 23) & 255u) - 147;
    u64 v = table.hi[idx] * m + ((table.lo[idx] * m) >> 24);
    if ( bits >> 31 ) v = -v;
    // NOTE: shifting out parity centers the signed remainder before conversion
    return { f64(i64(v << 1)) * 0x1.921fb54442d18p-63, (v + (u64(1) << 62)) & (u64(1) << 63) };
  }

  [[nodiscard, gnu::always_inline]] inline constexpr __angle
  __reduce(f32 x) noexcept
  {
    using hw::__madd_sd;
    // NOTE: keep the half wave centered independently of the active rounding mode
    constexpr f64 inv_pi = 0x1.45f306dc9c883p-2;
#if defined(__micron_arch_wasm_any) && !defined(__micron_fast_math)
    // NOTE: fixed nearest rounding lets the biased quotient supply parity without a saturating conversion
    const f64 biased = f64(x) * inv_pi + 0x1.8p52;
    const f64 n = biased - 0x1.8p52;
    const u64 sign = ieee::to_bits(biased) << 63;
#else
    f64 n;
#if ( defined(__micron_x86_sse4_1) || (defined(__micron_arch_arm64) && defined(__micron_arm_neon)) )                                       \
    && __micron_has_builtin(__builtin_roundeven)
    if ( !__builtin_is_constant_evaluated() )
      n = __builtin_roundeven(f64(x) * inv_pi);
    else
#endif
      n = f64(i32(__madd_sd(f64(x), inv_pi, __builtin_copysign(0.5, f64(x)))));
    const u64 sign = u64(i32(n)) << 63;
#endif
    if ( fused && !__builtin_is_constant_evaluated() ) {
      const f64 a = __madd_sd(n, -2 * half_pi, x);
      return { __madd_sd(n, -2 * tail, a), sign };
    }
    // NOTE: split pi so the leading product is exact without fused operations
    f64 a = f64(x) - n * 0x1.921fb54400000p+1;
#if defined(__micron_fast_math)
    a = hw::fp_barrier(a);
#endif
    return { a - n * 0x1.0b4611a626331p-33, sign };
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  __pole_factor(f64 r) noexcept
  {
    // NOTE: retain the low bits of the product of distances to both poles
    if ( fused && !__builtin_is_constant_evaluated() ) return hw::__madd_sd(-r, r, 0x1.3bd3cc9be45dep+1) + 0x1.692b71366cc04p-53;
    return ((half_pi - r) + tail) * ((half_pi + r) + tail);
  }

  inline constexpr f64 sin_coeff[6] = { 0x1.ffffffffda706p-1,   -0x1.5555554434636p-3, 0x1.11110c001fb1ep-7,
                                        -0x1.a017cff6f55c1p-13, 0x1.71701b5f183edp-19, -0x1.9a69e40361ed8p-26 };
  inline constexpr f64 cos_coeff[6] = { 0x1.9f02f622271c5p-2,   -0x1.3a76a46cb1b0ap-5, 0x1.5c7a7fc0edcc6p-10,
                                        -0x1.94e6415741651p-16, 0x1.22318a010e580p-22, -0x1.0fbf466c10afbp-29 };
  inline constexpr f64 tan_num[4] = { 0x1.3bd3cc9be5d6cp+1, -0x1.44ced264ad802p-2, 0x1.caa08b28a5dcdp-8, -0x1.42401742d1319p-16 };
  inline constexpr f64 tan_den[3] = { 1.0, -0x1.cfb10b86d7547p-5, 0x1.13527d3c4f91cp-11 };

  template<bool Cosine>
  [[nodiscard, gnu::always_inline]] inline constexpr f32
  __wave(f64 r, u64 sign) noexcept
  {
    using hw::__madd_sd;
    // NOTE: evaluate three coefficient pairs in parallel over the entire half wave
    const f64 z = r * r;
    const f64 w = z * z;
    const auto &coeff = Cosine ? cos_coeff : sin_coeff;
    const f64 a = __madd_sd(z, coeff[1], coeff[0]);
    const f64 b = __madd_sd(z, coeff[3], coeff[2]);
    const f64 c = __madd_sd(z, coeff[5], coeff[4]);
    const f64 scale = Cosine ? __pole_factor(r) : r;
    const f64 factor = ieee::from_bits<f64>(ieee::to_bits(scale) ^ sign);
    return f32(factor * __madd_sd(w, __madd_sd(w, c, b), a));
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  __tan(f64 r) noexcept
  {
    using hw::__madd_sd;
    const f64 z = r * r;
    // NOTE: factor out both poles so two short independent polynomials suffice
    const f64 lo = __madd_sd(z, tan_num[1], tan_num[0]);
    const f64 hi = __madd_sd(z, tan_num[3], tan_num[2]);
    const f64 p = __madd_sd(z * z, hi, lo);
    const f64 q = __madd_sd(z, __madd_sd(z, tan_den[2], tan_den[1]), tan_den[0]);
    const f64 d = __pole_factor(r);
    return f32((r * p) / (d * q));
  }

  enum class __op { sin, cos, tan, both };

  template<__op Op>
  [[gnu::always_inline]] inline constexpr f32
  __eval(f32 x, f32 *cosine = nullptr) noexcept
  {
    const u32 bits = ieee::__classification_bits(x);
    const u32 ax = bits & 0x7fffffffu;
    // NOTE: keep the integer quotient in range and the unfused leading product exact
    u32 limit = ieee::to_bits(f32(0x1p20));
    if ( fused && !__builtin_is_constant_evaluated() ) limit = ieee::to_bits(f32(0x1p32));
    __angle a;
    // NOTE: combine tiny and exceptional arguments with the large reduction branch
    if ( ax - tiny >= limit - tiny ) [[unlikely]] {
      if ( ax < tiny ) {
        if constexpr ( Op == __op::both ) *cosine = 1;
        return Op == __op::cos ? f32(1) : x;
      }
      if ( ax >= infinity ) {
        if constexpr ( Op == __op::both ) *cosine = ieee::qnan_v<f32>();
        if constexpr ( Op == __op::sin || Op == __op::cos )
          if ( ax > infinity ) return x;
        return ieee::qnan_v<f32>();
      }
      a = __large(bits);
    } else {
      a = __reduce(x);
    }
    if constexpr ( Op == __op::tan ) return __tan(a.r);
    if constexpr ( Op == __op::both ) *cosine = __wave<true>(a.r, a.sign);
    return __wave<Op == __op::cos>(a.r, a.sign);
  }
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  sin_f32(f32 x) noexcept
  {
    return __half_wave::__eval<__half_wave::__op::sin>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  cos_f32(f32 x) noexcept
  {
    return __half_wave::__eval<__half_wave::__op::cos>(x);
  }

  [[gnu::always_inline]] inline constexpr void
  sincos_f32(f32 x, f32 *s, f32 *c) noexcept
  {
    f32 cc;
    *s = __half_wave::__eval<__half_wave::__op::both>(x, &cc);
    *c = cc;
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  tan_f32(f32 x) noexcept
  {
    return __half_wave::__eval<__half_wave::__op::tan>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  asin_f32(f32 x) noexcept
  {
    return __arc<false>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  acos_f32(f32 x) noexcept
  {
    return __arc<true>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  atan_f32(f32 x) noexcept
  {
    return __atan(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  atan2_f32(f32 y, f32 x) noexcept
  {
    return __atan2(y, x);
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  sin(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::sin(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(sin_f32(f32(x)));
    else
      return F(sin_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  cos(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::cos(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(cos_f32(f32(x)));
    else
      return F(cos_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  tan(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::tan(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(tan_f32(f32(x)));
    else
      return F(tan_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[gnu::always_inline]] inline constexpr void
  sincos(F x, F &s, F &c) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) {
      micron::wasm::math::sincos(x, s, c);
      return;
    }
#endif
    if constexpr ( sizeof(F) == sizeof(f32) ) {
      f32 ss, cc;
      sincos_f32(f32(x), &ss, &cc);
      s = F(ss);
      c = F(cc);
    } else {
      f64 ss, cc;
      sincos_f64(f64(x), &ss, &cc);
      s = F(ss);
      c = F(cc);
    }
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  atan(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::atan(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(atan_f32(f32(x)));
    else
      return F(atan_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  atan2(F y, F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::atan2(y, x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(atan2_f32(f32(y), f32(x)));
    else
      return F(atan2_f64(f64(y), f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  asin(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::asin(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(asin_f32(f32(x)));
    else
      return F(asin_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  acos(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::acos(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(acos_f32(f32(x)));
    else
      return F(acos_f64(f64(x)));
  }

  [[nodiscard, gnu::flatten]] inline constexpr dd64
  sin_dd_f64_with_special(f64 x, bool *handled) noexcept
  {
    if ( ieee::is_nan(x) ) {
      *handled = true;
      return dd64{ x, 0.0 };
    }
    if ( ieee::is_inf(x) ) {
      *handled = true;
      return dd64{ ieee::qnan_v<f64>(), 0.0 };
    }
    if ( manip::fabs(x) < 0x1.0p-26 ) {
      *handled = true;
      return dd64{ x, 0.0 };
    }
    *handled = false;
    dd64 r;
    const int q = __rr::reduce_pio2_dd(x, &r);
    switch ( q ) {
    case 0:
      return ksin_dd_f64(r);
    case 1:
      return kcos_dd_f64(r);
    case 2: {
      dd64 v = ksin_dd_f64(r);
      return dd64{ -v.hi, -v.lo };
    }
    default: {
      dd64 v = kcos_dd_f64(r);
      return dd64{ -v.hi, -v.lo };
    }
    }
  }

  [[nodiscard, gnu::flatten]] inline constexpr dd64
  cos_dd_f64_with_special(f64 x, bool *handled) noexcept
  {
    if ( ieee::is_nan(x) ) {
      *handled = true;
      return dd64{ x, 0.0 };
    }
    if ( ieee::is_inf(x) ) {
      *handled = true;
      return dd64{ ieee::qnan_v<f64>(), 0.0 };
    }
    if ( manip::fabs(x) < 0x1.0p-26 ) {
      *handled = true;
      return dd64{ 1.0, 0.0 };
    }
    *handled = false;
    dd64 r;
    const int q = __rr::reduce_pio2_dd(x, &r);
    switch ( q ) {
    case 0:
      return kcos_dd_f64(r);
    case 1: {
      dd64 v = ksin_dd_f64(r);
      return dd64{ -v.hi, -v.lo };
    }
    case 2: {
      dd64 v = kcos_dd_f64(r);
      return dd64{ -v.hi, -v.lo };
    }
    default:
      return ksin_dd_f64(r);
    }
  }

  };      // namespace trig_ns
  };      // namespace mkbits
  };      // namespace math
};      // namespace micron

__micron_pop_options

#if defined(__micron_compiler_clang) && defined(__micron_fast_math) && !defined(__micron_arch_wasm_any) && !defined(__micron_arch_arm32)
#pragma float_control(pop)
#endif
