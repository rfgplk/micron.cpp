//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits.hpp"
#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../bits.hpp"
#include "../ieee.hpp"
#include "exp.hpp"
#include "log.hpp"
#include "manip.hpp"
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
  namespace hyp_ns
  {

  // NOTE: apply the factor of one half to the exponent before reconstruction near overflow
  template<bool Odd, typename F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  __sinh_cosh(F x) noexcept
  {
    constexpr bool single = sizeof(F) == sizeof(f32);
    const F ax = manip::fabs(x);
    if constexpr ( Odd ) {
      if ( ieee::to_bits(ax) < ieee::to_bits(F(0x1p-28)) ) [[unlikely]] return x;
    }
    f64 result;
    if ( ieee::to_bits(ax) >= ieee::to_bits(F(single ? 10 : 20)) ) [[unlikely]] {
      if ( ieee::is_nan(x) ) return x;
      if ( ax >= (single ? 89.41598629223294 : 0x1.633ce8fb9f87ep+9) ) {
        result = ieee::inf_v<f64>(0);
      } else {
        auto parts = exp_ns::__reduce<0, single>(ax);
        parts.scale -= u64(1) << 52;
        result = exp_ns::__finish<single>(parts);
      }
    } else {
      const auto parts = exp_ns::__reduce<0, single>(ax);
      if constexpr ( Odd ) {
        const f64 t = exp_ns::__finish<true, true>(parts);
        result = 0.5 * (t + t / (1.0 + t));
      } else {
        const f64 t = exp_ns::__finish<true>(parts);
        result = 0.5 * (t + 1.0 / t);
      }
    }
    if constexpr ( Odd ) return manip::copysign(F(result), x);
    return F(result);
  }

  template<typename F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  __tanh(F x) noexcept
  {
    constexpr bool single = sizeof(F) == sizeof(f32);
    const F ax = manip::fabs(x);
    if ( ieee::to_bits(ax) < ieee::to_bits(F(0x1p-28)) ) [[unlikely]] return x;
    if ( ieee::to_bits(ax) >= ieee::to_bits(F(single ? 10 : 20)) ) [[unlikely]]
      return ieee::is_nan(x) ? x : manip::copysign(F(1), x);
    const auto parts = exp_ns::__reduce<0, single>(2.0 * ax);
    const f64 t = exp_ns::__finish<true, true>(parts);
    return manip::copysign(F(t / (t + 2.0)), x);
  }

  // NOTE: the inverse hyperbolic functions supply positive normal arguments to the logarithm
  template<bool Single>
  [[nodiscard, gnu::always_inline]] inline constexpr f64
  __log_positive(f64 u) noexcept
  {
    return log_ns::__positive<Single>(ieee::to_bits(u)).to_double();
  }

  template<typename F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  __asinh(F x) noexcept
  {
    constexpr bool single = sizeof(F) == sizeof(f32);
    const f64 ax = manip::fabs(x);
    if ( ieee::to_bits(ax) >= ieee::to_bits(f64(0x1p28)) ) [[unlikely]] {
      if ( ieee::is_nan(x) || ieee::is_inf(x) ) return x;
      const f64 r = __log_positive<single>(ax) + 0x1.62e42fefa39efp-1;
      return manip::copysign(F(r), x);
    }
    if ( ax < (single ? 0x1p-12 : 0x1p-27) ) return x;
    const f64 s = hw::sqrt_sd(hw::__madd_sd(ax, ax, 1.0));
    if constexpr ( !single ) {
      if ( ax < 1.0 ) return manip::copysign(F(log_ns::log1p_f64(ax + ax * ax / (1.0 + s))), x);
    }
    return manip::copysign(F(__log_positive<single>(ax + s)), x);
  }

  template<typename F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  __acosh(F x) noexcept
  {
    constexpr bool single = sizeof(F) == sizeof(f32);
    const f64 a = x;
    if ( ieee::to_bits(a) - ieee::to_bits(f64(1.0)) >= (u64(28) << 52) ) [[unlikely]] {
      if ( ieee::is_nan(x) ) return x;
      if ( x < 1 ) return ieee::qnan_v<F>();
      if ( ieee::is_inf(x) ) return x;
      return F(__log_positive<single>(a) + 0x1.62e42fefa39efp-1);
    }
    const f64 t = a - 1.0;
    const f64 s = hw::sqrt_sd(t * (a + 1.0));
    if constexpr ( !single ) {
      if ( t < 0.5 ) return F(log_ns::log1p_f64(t + s));
    }
    return F(__log_positive<single>(a + s));
  }

  template<typename F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  __atanh(F x) noexcept
  {
    constexpr bool single = sizeof(F) == sizeof(f32);
    const f64 ax = manip::fabs(x);
    if ( ieee::to_bits(ax) >= ieee::to_bits(f64(1.0)) ) [[unlikely]] {
      if ( ieee::is_nan(x) ) return x;
      if ( ax == 1.0 ) return manip::copysign(ieee::inf_v<F>(0), x);
      return ieee::qnan_v<F>();
    }
    if ( ax < (single ? 0x1p-12 : 0x1p-28) ) return x;
    const f64 t = ax + ax;
    if constexpr ( !single ) {
      if ( ax < 0.5 ) return manip::copysign(F(0.5 * log_ns::log1p_f64(t + t * ax / (1.0 - ax))), x);
    }
    const f64 u = 1.0 + t / (1.0 - ax);
    return manip::copysign(F(0.5 * __log_positive<single>(u)), x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  sinh_f64(f64 x) noexcept
  {
    return __sinh_cosh<true>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  cosh_f64(f64 x) noexcept
  {
    return __sinh_cosh<false>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  tanh_f64(f64 x) noexcept
  {
    return __tanh(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  asinh_f64(f64 x) noexcept
  {
    return __asinh(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  acosh_f64(f64 x) noexcept
  {
    return __acosh(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  atanh_f64(f64 x) noexcept
  {
    return __atanh(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  sinh_f32(f32 x) noexcept
  {
    return __sinh_cosh<true>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  cosh_f32(f32 x) noexcept
  {
    return __sinh_cosh<false>(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  tanh_f32(f32 x) noexcept
  {
    return __tanh(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  asinh_f32(f32 x) noexcept
  {
    return __asinh(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  acosh_f32(f32 x) noexcept
  {
    return __acosh(x);
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  atanh_f32(f32 x) noexcept
  {
    return __atanh(x);
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  sinh(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::sinh(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(sinh_f32(f32(x)));
    else
      return F(sinh_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  cosh(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::cosh(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(cosh_f32(f32(x)));
    else
      return F(cosh_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  tanh(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::tanh(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(tanh_f32(f32(x)));
    else
      return F(tanh_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  asinh(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::asinh(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(asinh_f32(f32(x)));
    else
      return F(asinh_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  acosh(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::acosh(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(acosh_f32(f32(x)));
    else
      return F(acosh_f64(f64(x)));
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  atanh(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::atanh(x);
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(atanh_f32(f32(x)));
    else
      return F(atanh_f64(f64(x)));
  }

  };      // namespace hyp_ns
  };      // namespace mkbits
  };      // namespace math
};      // namespace micron

__micron_pop_options