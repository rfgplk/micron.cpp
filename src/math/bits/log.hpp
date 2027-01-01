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
  template<bool Single, bool Split = false, bool Binary = false, bool PlusOne = false>
  [[nodiscard, gnu::always_inline]] inline constexpr dd64
  __positive(u64 bits, f64 argument = 0.0) noexcept
  {
#if defined(__micron_compiler_clang)
#pragma clang fp reassociate(off)
#endif
    using namespace coeff::log_f64_data;
    constexpr u64 origin = 0x3fe6000000000000ULL;
    const u64 t = bits - origin;
    const u64 scale = t & ~ieee::traits<f64>::mant_mask;
    const f64 k = f64(i32(i64(t) >> 52));
    const u64 m_bits = bits - scale;
    const f64 m = ieee::from_bits<f64>(m_bits);
    const auto &entry = __log_table[(t >> 45) & 127];
    const f64 inv = entry.inv;
    f64 r;
#if defined(__micron_hw_fma)
    if !consteval {
      if constexpr ( PlusOne && !Single ) {
        // fuse the original argument with the scaled reciprocal to avoid rounding one plus x
        const f64 factor = ieee::from_bits<f64>(ieee::to_bits(inv) - scale);
        r = hw::__madd_sd(argument, factor, factor - 1.0);
      } else {
        r = hw::__madd_sd(m, inv, -1.0);
      }
    } else
#endif
    {
      // the product of a widened float and the eight bit reciprocal is exact
      if constexpr ( Single ) {
        r = m * inv - 1.0;
      } else {
        const f64 high = ieee::from_bits<f64>(m_bits & ~u64(255));
        r = dd::__keep(high * inv - 1.0) + dd::__keep(m - high) * inv;
      }
    }

    const f64 z = r * r;
    if constexpr ( Single ) {
      // combine the split table entry in double precision for the shorter single precision polynomial
      const f64 center = entry.hi + entry.lo;
      const f64 a = Binary ? center : hw::__madd_sd(k, 0x1.62e42fefa39efp-1, center);
      const f64 p = hw::__madd_sd(r, 0x1.5555555279db3p-2, -0x1.fffffffeaaa5bp-2);
      const f64 q = hw::__madd_sd(r, 0x1.999f5087b2383p-3, -0x1.0002aab22ac11p-2);
      const f64 tail = hw::__madd_sd(z, hw::__madd_sd(z, q, p), r);
      if constexpr ( Binary ) return { hw::__madd_sd(a + tail, 0x1.71547652b82fep+0, k), 0.0 };
      return { a, tail };
    }
    const f64 a = Binary ? entry.hi : hw::__madd_sd(k, ln2_hi, entry.hi);
    const f64 b = Binary ? entry.lo : hw::__madd_sd(k, ln2_lo, entry.lo);
    if constexpr ( Split ) {
      // NOTE: a large exponent magnifies the quadratic rounding error when the base is near one
      const auto sum = dd::fast_two_sum(a, r);
      const f64 tail = hw::__madd_sd(z, hw::__madd_sd(r, -0.1, 1.0 / 9), hw::__madd_sd(r, -0.125, 1.0 / 7));
      const f64 head = hw::__madd_sd(r, -1.0 / 6, 0.2);
      const f64 rest = hw::__madd_sd(z, hw::__madd_sd(z, tail, head), hw::__madd_sd(r, -0.25, 1.0 / 3));
      const f64 corr = hw::__madd_sd(z * r, rest, b);
      const auto d = dd::fast_two_sum(sum.hi, -0.5 * z);
      f64 err;
#if defined(__micron_hw_fma)
      if !consteval {
        err = hw::__madd_sd(-0.5 * r, r, 0.5 * z);
      } else
#endif
      {
        const f64 rh = ieee::from_bits<f64>(ieee::to_bits(r) & ~u64(0x7ffffff));
        const f64 rl = r - rh;
        err = -0.5 * (((rh * rh - z) + 2 * rh * rl) + rl * rl);
      }
      return dd::fast_two_sum(d.hi, d.lo + sum.lo + (corr + err));
    } else {
      // degree five chebyshev expansion of the quadratic remainder on plus or minus one over one hundred twenty eight
      const f64 p = hw::__madd_sd(r, 0x1.5555555555587p-2, -0x1.0000000000008p-1);
      const f64 q = hw::__madd_sd(r, 0x1.9999998d278cbp-3, -0x1.fffffff6ffd33p-3);
      const f64 h = hw::__madd_sd(r, 0x1.249882224f733p-3, -0x1.555b556bbc0bcp-3);
      const f64 poly = hw::__madd_sd(z * z, h, hw::__madd_sd(z, q, p));
      f64 bias = b;
      if constexpr ( PlusOne ) {
#if defined(__micron_hw_fma)
        if consteval
#endif
        {
          // without fusion correct the rounded sum using two more terms of the geometric series for the reciprocal
          const f64 error = argument - hw::fp_barrier(ieee::from_bits<f64>(bits) - 1.0);
          const f64 factor = ieee::from_bits<f64>((u64(1024) << 52) - scale);
          const f64 delta = (0.5 * error) * factor;
          bias = hw::__madd_sd(delta * inv, 1.0 + (z - r), b);
        }
      }
      const f64 low = hw::__madd_sd(z, poly, bias);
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
    u64 bits;
    if constexpr ( single && !PlusOne ) {
      const u32 raw = ieee::__classification_bits(x);
      if ( raw - 0x00800000u >= 0x7f000000u ) [[unlikely]] {
        if ( (raw & 0x7fffffffu) > 0x7f800000u || raw == 0x7f800000u ) return x;
        if ( (raw << 1) == 0 ) return ieee::inf_v<F>(1);
        if ( raw >> 31 ) return ieee::qnan_v<F>();
        bits = ieee::to_bits(f64(raw) * 0x1p-149);
      } else {
        bits = (u64(raw) << 29) + (u64(1023 - 127) << 52);
      }
    } else {
      constexpr u64 infinity = ieee::traits<f64>::exp_mask;
      f64 u = f64(x);
      if constexpr ( PlusOne ) {
        if ( (ieee::__classification_bits(x) << 1) < (ieee::to_bits(F(single ? 0x1p-25 : 0x1p-54)) << 1) ) [[unlikely]]
          return x;
        u = 1.0 + f64(x);
#if !defined(__micron_hw_fma)
        if constexpr ( !single ) u = hw::fp_barrier(u);
#endif
      }
      bits = ieee::__classification_bits(u);
      constexpr u32 limit = PlusOne && !single ? 0x7fd00000u : 0x7ff00000u;
      if ( u32(bits >> 32) - 0x00100000u >= limit - 0x00100000u ) [[unlikely]] {
        if ( ieee::is_nan(x) || bits == infinity ) return x;
        if ( (bits << 1) == 0 ) return ieee::inf_v<F>(1);
        if ( bits >> 63 ) return ieee::qnan_v<F>();
        if constexpr ( PlusOne && !single ) {
          // NOTE: the scaled reciprocal can become subnormal when one is already negligible
          return F(__positive<false>(bits).to_double());
        } else {
          bits = __normalize(bits);
        }
      }
    }
    const auto value = __positive<single, false, Base == 2, PlusOne>(bits, PlusOne ? f64(x) : 0.0);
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
    // share the split logarithm used by exponentiation to retain the low part without a double double division
    return __positive<false, true>(__normalize(ieee::to_bits(x)));
  }

  [[nodiscard, gnu::flatten]] inline constexpr dd64
  log_dd_f64_with_special(f64 x, bool *handled) noexcept
  {
    const auto bits = ieee::__classification_bits(x);
    *handled = bits - 1 >= ieee::traits<f64>::exp_mask - 1;
    if ( *handled ) [[unlikely]] {
      if ( ieee::is_nan(x) || bits == ieee::traits<f64>::exp_mask ) return { x, 0.0 };
      if ( (bits << 1) == 0 ) return { ieee::inf_v<f64>(1), 0.0 };
      return { ieee::qnan_v<f64>(), 0.0 };
    }
    return log_dd_kernel_f64(x);
  }

  };      // namespace log_ns
  };      // namespace mkbits
  };      // namespace math
};      // namespace micron

__micron_pop_options