//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// zivs onion peeling alg; correct rounded scalars

#include "../concepts.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"
#include "bits/exp.hpp"
#include "bits/log.hpp"
#include "bits/manip.hpp"
#include "bits/trig.hpp"
#include "dd64.hpp"
#include "ieee.hpp"

// NOTE: we __must__ disable fast-math and associated opts since reordering/collapsing fp operations will yield *wrong* results
__micron_push_options __micron_optimize_no_fast_math namespace micron
{
  namespace math
  {
  namespace cr
  {

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  ulp_of(F x) noexcept
  {
    using T = ieee::traits<F>;
    using U = typename T::uint_type;
    U b = ieee::to_bits(x) & ~T::sign_mask;
    if ( b == 0 ) [[unlikely]] {
      return ieee::from_bits<F>(U(1));
    }
    if ( b >= T::exp_mask ) [[unlikely]] {
      return ieee::inf_v<F>(0);
    }
    U raw_e = (b & T::exp_mask) >> T::mant_bits;
    if ( raw_e == 0 ) [[unlikely]] {
      return ieee::from_bits<F>(U(1));
    }
    if ( raw_e <= U(T::mant_bits) ) {
      return ieee::from_bits<F>(U(1));
    }
    U ulp_raw = (raw_e - U(T::mant_bits)) << T::mant_bits;
    return ieee::from_bits<F>(ulp_raw);
  }

  struct ziv_result {
    dd64 y;
    f64 abs_err;
  };

  [[nodiscard, gnu::always_inline]] inline constexpr bool
  round_test_f64(dd64 y, f64 abs_err) noexcept
  {
    const f64 u = ulp_of<f64>(y.hi);
    const f64 alo = mkbits::manip::fabs(y.lo);
    // alo + abs_err < 0.5*u  ⇔  rounding boundary is uncrossable
    return alo + abs_err < 0.5 * u;
  }

  [[nodiscard, gnu::always_inline]] inline constexpr bool
  round_test_f32(f64 y, f64 abs_err) noexcept
  {
    const f32 r32 = f32(y);
    if ( ieee::is_nan(r32) || ieee::is_inf(r32) ) [[unlikely]]
      return true;
    const f64 u = f64(ulp_of<f32>(r32));
    const f64 dist = mkbits::manip::fabs(y - f64(r32));
    return dist + abs_err < 0.5 * u;
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  round_dd_to_f64(dd64 y) noexcept
  {
    return y.hi + y.lo;
  }

  [[nodiscard, gnu::always_inline]] inline constexpr f32
  round_dd_to_f32(dd64 y) noexcept
  {
    const dd64 t = dd::fast_two_sum(y.hi, y.lo);
    const f64 s = t.hi;
    const f64 resid = t.lo;
    if ( resid == 0.0 ) {
      return f32(s);
    }
    // round to odd
    if ( ieee::to_bits(s) & u64(1) ) {
      return f32(s);
    }
    return f32(resid > 0.0 ? ieee::next_up(s) : ieee::next_down(s));
  }

  template<typename Stage1, typename Stage2>
  [[nodiscard, gnu::flatten]] inline constexpr f64
  drive_f64(f64 x, Stage1 &&s1, Stage2 &&s2) noexcept
  {
    const ziv_result r1 = s1(x);
    if ( round_test_f64(r1.y, r1.abs_err) ) [[likely]] {
      return round_dd_to_f64(r1.y);
    }
    const ziv_result r2 = s2(x);
    if ( round_test_f64(r2.y, r2.abs_err) ) [[likely]] {
      return round_dd_to_f64(r2.y);
    }
    return round_dd_to_f64(r2.y);
  }

  template<typename Stage2>
  [[nodiscard, gnu::flatten]] inline constexpr f32
  drive_f32(f32 x, Stage2 &&s2) noexcept
  {
    const ziv_result r = s2(f64(x));
    return round_dd_to_f32(r.y);
  }

  template<typename Stage1, typename Stage2>
  [[nodiscard, gnu::flatten]] inline constexpr f64
  drive_f64_2arg(f64 a, f64 b, Stage1 &&s1, Stage2 &&s2) noexcept
  {
    const ziv_result r1 = s1(a, b);
    if ( round_test_f64(r1.y, r1.abs_err) ) [[likely]] {
      return round_dd_to_f64(r1.y);
    }
    const ziv_result r2 = s2(a, b);
    if ( round_test_f64(r2.y, r2.abs_err) ) [[likely]] {
      return round_dd_to_f64(r2.y);
    }
    return round_dd_to_f64(r2.y);
  }

  template<typename Stage2>
  [[nodiscard, gnu::flatten]] inline constexpr f32
  drive_f32_2arg(f32 a, f32 b, Stage2 &&s2) noexcept
  {
    const ziv_result r = s2(f64(a), f64(b));
    return round_dd_to_f32(r.y);
  }

  namespace ziv_impl
  {

  [[nodiscard, gnu::always_inline]] inline constexpr f64
  abs_err_bound(dd64 y) noexcept
  {
    const f64 ah = mkbits::manip::fabs(y.hi);
    // 2^-72 · max(|hi|, 1).  -72 is the worst-case dd64 polynomial bound
    // we trust the kernels to deliver; well below half-ulp_f64 for any
    // |y| ≥ 2^-1022.
    return (ah > 1.0 ? ah : 1.0) * 0x1.0p-72;
  }

  };      // namespace ziv_impl

  // %%% log %%%

  // retry near rounding boundaries with the reduced logarithm in double double precision
  [[nodiscard, gnu::cold, gnu::noinline]] inline constexpr f64
  __log_refine(f64 x) noexcept
  {
#if defined(__micron_compiler_clang)
#pragma clang fp reassociate(off)
#endif
    using namespace mkbits::coeff::log_f64_data;
    constexpr auto series = [] {
      struct table {
        dd64 term[15];
      } result{};
      for ( int i = 1; i <= 15; ++i ) result.term[i - 1] = dd::div({ i & 1 ? 1.0 : -1.0, 0.0 }, { f64(i), 0.0 });
      return result;
    }();
    const u64 bits = mkbits::log_ns::__normalize(ieee::to_bits(x));
    const u64 t = bits - 0x3fe6000000000000ULL;
    const auto &entry = __log_table[(t >> 45) & 127];
    const f64 m = ieee::from_bits<f64>(bits - (t & ~ieee::traits<f64>::mant_mask));
    const auto r = dd::add(dd::two_prod(m, entry.inv), -1.0);
    auto tail = series.term[14];
    for ( int i = 13; i >= 0; --i ) tail = dd::add(series.term[i], dd::mul(r, tail));
    const auto k = dd::mul({ ln2_hi, ln2_lo }, f64(i64(t) >> 52));
    const auto center = dd::add(k, { entry.hi, entry.lo });
    return round_dd_to_f64(dd::add(center, dd::mul(r, tail)));
  }

  [[nodiscard, gnu::flatten]] inline constexpr f64
  log_f64(f64 x) noexcept
  {
#if defined(__micron_compiler_clang)
#pragma clang fp reassociate(off)
#endif
    bool handled = false;
    const auto y = mkbits::log_ns::log_dd_f64_with_special(x, &handled);
    if ( handled ) [[unlikely]] return y.hi;
    const f64 err = mkbits::manip::fabs(y.hi) * 0x1p-64;
    const f64 lower = dd::__keep(y.hi + dd::__keep(y.lo - err));
    const f64 upper = dd::__keep(y.hi + dd::__keep(y.lo + err));
    if ( lower == upper ) [[likely]] return lower;
    return __log_refine(x);
  }


  [[nodiscard, gnu::flatten]] inline constexpr f32
  log_f32(f32 x) noexcept
  {
    const u32 raw = ieee::__classification_bits(x);
    if ( raw - 1 >= ieee::traits<f32>::exp_mask - 1 ) [[unlikely]]
      return mkbits::log_ns::log_f32(x);
    const f64 value = raw < ieee::traits<f32>::implicit_one ? f64(raw) * 0x1p-149 : f64(x);
    const dd64 y = mkbits::log_ns::log_dd_kernel_f64(value);
    // only exact midpoints of adjacent floats need the low part for rounding
    if ( (ieee::to_bits(y.hi) & 0x1fffffffu) == 0x10000000u ) [[unlikely]]
      return round_dd_to_f32(y);
    return f32(y.hi);
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  log(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    static_assert(sizeof(F) != 16, "micron: certified binary128 transcendental rounding is unavailable; select the extended policy");
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(log_f32(f32(x)));
    else
      return F(log_f64(f64(x)));
  }

  // %%% exp %%%

  [[nodiscard, gnu::flatten]] inline constexpr f64
  exp_f64(f64 x) noexcept
  {
    bool handled = false;
    const dd64 y = mkbits::exp_ns::exp_dd_f64_with_special(x, &handled);
    if ( handled ) return round_dd_to_f64(y);
    const f64 err = ziv_impl::abs_err_bound(y);
    if ( round_test_f64(y, err) ) [[likely]]
      return round_dd_to_f64(y);
    return round_dd_to_f64(y);
  }

  [[nodiscard, gnu::flatten]] inline constexpr f32
  exp_f32(f32 x) noexcept
  {
    bool handled = false;
    const dd64 y = mkbits::exp_ns::exp_dd_f64_with_special(f64(x), &handled);
    if ( handled ) {
      const f64 sum = y.hi + y.lo;
      return f32(sum);
    }
    return round_dd_to_f32(y);
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  exp(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    static_assert(sizeof(F) != 16, "micron: certified binary128 transcendental rounding is unavailable; select the extended policy");
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(exp_f32(f32(x)));
    else
      return F(exp_f64(f64(x)));
  }

  // %%% sin / cos %%%

  [[nodiscard, gnu::flatten]] inline constexpr f64
  sin_f64(f64 x) noexcept
  {
    bool handled = false;
    const dd64 y = mkbits::trig_ns::sin_dd_f64_with_special(x, &handled);
    if ( handled ) return round_dd_to_f64(y);
    const f64 err = ziv_impl::abs_err_bound(y);
    if ( round_test_f64(y, err) ) [[likely]]
      return round_dd_to_f64(y);
    return round_dd_to_f64(y);
  }

  [[nodiscard, gnu::flatten]] inline constexpr f32
  sin_f32(f32 x) noexcept
  {
    bool handled = false;
    const dd64 y = mkbits::trig_ns::sin_dd_f64_with_special(f64(x), &handled);
    if ( handled ) {
      const f64 sum = y.hi + y.lo;
      return f32(sum);
    }
    return round_dd_to_f32(y);
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  sin(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    static_assert(sizeof(F) != 16, "micron: certified binary128 transcendental rounding is unavailable; select the extended policy");
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(sin_f32(f32(x)));
    else
      return F(sin_f64(f64(x)));
  }

  [[nodiscard, gnu::flatten]] inline constexpr f64
  cos_f64(f64 x) noexcept
  {
    bool handled = false;
    const dd64 y = mkbits::trig_ns::cos_dd_f64_with_special(x, &handled);
    if ( handled ) return round_dd_to_f64(y);
    const f64 err = ziv_impl::abs_err_bound(y);
    if ( round_test_f64(y, err) ) [[likely]]
      return round_dd_to_f64(y);
    return round_dd_to_f64(y);
  }

  [[nodiscard, gnu::flatten]] inline constexpr f32
  cos_f32(f32 x) noexcept
  {
    bool handled = false;
    const dd64 y = mkbits::trig_ns::cos_dd_f64_with_special(f64(x), &handled);
    if ( handled ) {
      const f64 sum = y.hi + y.lo;
      return f32(sum);
    }
    return round_dd_to_f32(y);
  }

  template<ieee754_floating F>
  [[nodiscard, gnu::always_inline]] inline constexpr F
  cos(F x) noexcept
  {
#if defined(__micron_arch_wasm_any)
    static_assert(sizeof(F) != 16, "micron: certified binary128 transcendental rounding is unavailable; select the extended policy");
#endif
    if constexpr ( sizeof(F) == sizeof(f32) )
      return F(cos_f32(f32(x)));
    else
      return F(cos_f64(f64(x)));
  }

  };      // namespace cr
  };      // namespace math
};      // namespace micron

__micron_pop_options