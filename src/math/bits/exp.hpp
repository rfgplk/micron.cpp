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
#include "coeff/exp_f32.hpp"
#include "coeff/exp_f64.hpp"
#include "impl.hpp"
#include "manip.hpp"
#include "round.hpp"

#if defined(__micron_arch_wasm_any)
#include "../../bits/wasm/math/extended.hpp"
#endif
// NOTE: we __must__ disable fast-math and associated opts since reordering/collapsing fp operations will yield *wrong* results
__micron_push_options __micron_optimize_no_unsafe_math namespace micron
{
  namespace math
  {
  namespace mkbits
  {
  namespace exp_ns
  {

  struct __exp_parts {
    u64 scale;
    f64 delta;
  };

  // NOTE: adding the bias rounds to an integer and leaves the table index in its low bits
  template<int Base, bool Single, bool WithTail = false>
  [[nodiscard, gnu::always_inline]] inline constexpr __exp_parts
  __reduce(f64 x, f64 tail = 0.0) noexcept
  {
#if defined(__micron_compiler_clang)
#pragma clang fp reassociate(off)
#endif
    using namespace coeff::exp_f64_data;
    constexpr f64 bias = 0x1.8p52;
    constexpr f64 inv = Base == 2 ? 32.0 : Base == 10 ? 0x1.a934f0979a371p+6 : inv_ln2_32;
    const f64 shifted = dd::__keep(hw::__madd_sd(x, inv, bias));
    const f64 n = shifted - bias;
    const u64 bits = ieee::to_bits(shifted);
    const u64 j = bits & 31;
    const u64 scale = ieee::to_bits(twoN[j]) + ((bits & ~u64(31)) << 47);

    // NOTE: split the step so the leading product is exact without hardware fma
    f64 r;
    if constexpr ( Base == 2 ) {
      r = hw::__madd_sd(n, -0x1p-5, x) * 0x1.62e42fefa39efp-1;
    } else if constexpr ( Base == 10 ) {
      r = dd::__keep(hw::__madd_sd(n, -0x1.34413509f0000p-7, x));
      r = hw::__madd_sd(n, -0x1.e7fbcc47c4acdp-45, r) * 0x1.26bb1bbb55516p+1;
    } else if constexpr ( Single ) {
      r = hw::__madd_sd(n, -0x1.62e42fefa39efp-6, x);
    } else {
      r = dd::__keep(hw::__madd_sd(n, -ln2_32_hi, x));
      r = hw::__madd_sd(n, -0x1.cf79abc9e3b3ap-45, r);
      if constexpr ( WithTail ) r += tail;
    }

    // NOTE: independent coefficient pairs shorten the multiply add dependency chain
    const f64 z = r * r;
    const f64 p = hw::__madd_sd(r, rem[1], rem[0]);
    if constexpr ( Single ) {
      return { scale, hw::__madd_sd(z, hw::__madd_sd(z, rem[2], p), r) };
    } else {
      const f64 q = hw::__madd_sd(r, rem[3], rem[2]);
      const f64 h = hw::__madd_sd(r, 1.0 / 5040.0, rem[4]);
      const f64 t = hw::__madd_sd(z * z, h, hw::__madd_sd(z, q, p));
      return { scale, dd::__keep(r + hw::__madd_sd(z, t, __twoN_tail[j])) };
    }
  }

  // NOTE: the scale can cross either normal exponent boundary before the final correction
  template<bool NormalScale, bool MinusOne = false>
  [[nodiscard, gnu::always_inline]] inline constexpr f64
  __finish(__exp_parts p) noexcept
  {
#if defined(__micron_compiler_clang)
#pragma clang fp reassociate(off)
#endif
    constexpr u64 unit = u64(1) << 52;
    if constexpr ( !NormalScale ) {
      if ( p.scale - unit >= 2046 * unit ) [[unlikely]] {
        if ( (p.scale & (u64(1) << 63)) || p.scale < unit ) {
          const f64 s = ieee::from_bits<f64>(p.scale + 64 * unit);
          return dd::__keep(hw::__madd_sd(s, p.delta, s)) * 0x1p-64;
        }
        const f64 s = ieee::from_bits<f64>(p.scale - unit);
        // NOTE: a compiler must not double the scale before the negative correction
        return dd::__keep(hw::__madd_sd(s, p.delta, s)) * 2.0;
      }
    }
    const f64 s = ieee::from_bits<f64>(p.scale);
    if constexpr ( MinusOne ) return hw::__madd_sd(s, p.delta, dd::__keep(s - 1.0));
    return hw::__madd_sd(s, p.delta, s);
  }

  template<int Base, bool MinusOne = false, typename F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  __exp(F x) noexcept
  {
    constexpr bool single = sizeof(F) == sizeof(f32);
    constexpr F bound = single ? (Base == 10 ? 32 : 64) : (Base == 10 ? 256 : 512);
    if ( ieee::to_bits(manip::fabs(x)) >= ieee::to_bits(bound) ) [[unlikely]] {
      if ( ieee::is_nan(x) ) return x;
      if constexpr ( single ) {
        constexpr f64 upper = Base == 2 ? 128.0 : Base == 10 ? 0x1.34413509f79ffp+5 : 0x1.62e42fefa39efp+6;
        constexpr f64 lower = Base == 2 ? -150.0 : Base == 10 ? -0x1.693c6a27ae2f7p+5 : -0x1.9fe3682cd3be4p+6;
        if ( x >= upper ) return ieee::inf_v<F>(0);
        if ( x <= lower ) return MinusOne ? F(-1) : F(0);
      } else {
        constexpr f64 upper = Base == 2 ? 1024.0 : Base == 10 ? 0x1.34413509f79ffp+8 : 0x1.62e42fefa39f0p+9;
        constexpr f64 lower = Base == 2 ? -1075.0 : Base == 10 ? -0x1.439b746e36b53p+8 : -0x1.74910d52d3052p+9;
        if ( x >= upper ) return ieee::inf_v<F>(0);
        if ( x <= lower ) return MinusOne ? F(-1) : F(0);
      }
    }
    if constexpr ( MinusOne ) {
      if ( manip::fabs(x) < 0x1p-54 ) [[unlikely]] return x;
      if ( x < -38.0 ) [[unlikely]] return F(-1);
    }
    return F(__finish<single, MinusOne>(__reduce<Base, single>(x)));
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  exp_f64(f64 x) noexcept
  {
    return __exp<0>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  exp_f32(f32 x) noexcept
  {
    return __exp<0>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  expm1_f64(f64 x) noexcept
  {
    return __exp<0, true>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  expm1_f32(f32 x) noexcept
  {
    return __exp<0, true>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  exp2_f64(f64 x) noexcept
  {
    return __exp<2>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  exp2_f32(f32 x) noexcept
  {
    return __exp<2>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  exp10_f64(f64 x) noexcept
  {
    return __exp<10>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  exp10_f32(f32 x) noexcept
  {
    return __exp<10>(x);
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  exp(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::exp(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(exp_f32(f32(x)));
    else
      return F(exp_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  exp2(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::exp2(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(exp2_f32(f32(x)));
    else
      return F(exp2_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  exp10(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::exp10(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(exp10_f32(f32(x)));
    else
      return F(exp10_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  expm1(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::expm1(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(expm1_f32(f32(x)));
    else
      return F(expm1_f64(f64(x)));
  }

  [[nodiscard, gnu::flatten]] inline constexpr dd64
  exp_dd_kernel_f64(f64 x) noexcept
  {
    using namespace coeff::exp_f64_data;

    const f64 fN = round_ns::rint<f64>(x * inv_ln2_32);
    const i64 N = i64(fN);
    const f64 r_hi = hw::fmadd_sd(-fN, ln2_32_hi, x);
    const f64 r_corr = -fN * ln2_32_lo;
    const dd64 r_dd = dd::add(dd64{ r_hi, 0.0 }, r_corr);

    dd64 p = dd64{ rem[4], 0.0 };
    p = dd::add(dd::mul(p, r_dd), rem[3]);
    p = dd::add(dd::mul(p, r_dd), rem[2]);
    p = dd::add(dd::mul(p, r_dd), rem[1]);
    p = dd::add(dd::mul(p, r_dd), rem[0]);

    const dd64 r_sq = dd::mul(r_dd, r_dd);
    const dd64 one_plus_r = dd::add(dd64{ 1.0, 0.0 }, r_dd);
    const dd64 r2P = dd::mul(r_sq, p);
    const dd64 exp_r = dd::add(one_plus_r, r2P);

    const i64 j = N & 31;
    const i32 k = i32(N >> 5);
    const dd64 t = dd::mul(dd64{ twoN[j], 0.0 }, exp_r);

    const f64 hi = manip::ldexp<f64>(t.hi, int(k));
    const f64 lo = manip::ldexp<f64>(t.lo, int(k));
    return dd64{ hi, lo };
  }

  [[nodiscard, gnu::flatten]] inline constexpr dd64
  exp_dd_f64_with_special(f64 x, bool *handled) noexcept
  {
    if ( ieee::is_nan(x) ) {
      *handled = true;
      return dd64{ x, 0.0 };
    }
    if ( x > 0x1.62e42fefa39efp+9 ) {      // 709.7827128933840: largest x with finite exp(x)
      *handled = true;
      return dd64{ ieee::inf_v<f64>(0), 0.0 };
    }
    if ( x < -745.13 ) {
      *handled = true;
      return dd64{ 0.0, 0.0 };
    }
    if ( x == 0.0 ) {
      *handled = true;
      return dd64{ 1.0, 0.0 };
    }
    *handled = false;
    return exp_dd_kernel_f64(x);
  }

  };      // namespace exp_ns
  };      // namespace mkbits
  };      // namespace math
};      // namespace micron

__micron_pop_options