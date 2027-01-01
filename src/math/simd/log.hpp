//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__arch.hpp"
#if defined(__micron_arch_wasm_any)
#include "../../bits/wasm/math/packed.hpp"
#elif defined(__micron_math_packed) && !defined(__micron_simd_generic)

#include "../../simd/aliases.hpp"
#include "../../simd/intrin.hpp"
#include "../../types.hpp"
#include "../bits/coeff/log_f32.hpp"
#include "../bits/coeff/log_f64.hpp"
#include "../bits/log.hpp"
#include "../ieee.hpp"
#include "_dispatch.hpp"

__micron_diagnostic_push __micron_diagnostic_ignored("-Wpedantic") __micron_diagnostic_ignored("-Wignored-attributes") namespace micron
{
  namespace math
  {
  namespace mk
  {
  namespace __log_simd
  {

  // isolate exceptional lanes so the common path only tests one mask
  template<int Base, typename V>
  [[gnu::cold, gnu::noinline]] inline V
  __repair(V u, V y) noexcept
  {
    using F = elem_t<V>;
    using T = ieee::traits<F>;

    struct __packet {
      F lane[lanes_v<V>];
    };

    const auto in = __builtin_bit_cast(__packet, u);
    auto out = __builtin_bit_cast(__packet, y);
    for ( usize i = 0; i < lanes_v<V>; ++i ) {
      const auto raw = ieee::__classification_bits(in.lane[i]);
      if ( raw - (T::mant_mask + 1) < T::exp_mask - (T::mant_mask + 1) ) continue;
      if ( (raw << 1) == 0 )
        out.lane[i] = ieee::inf_v<F>(1);
      else if ( raw == T::exp_mask )
        out.lane[i] = in.lane[i];
      else if ( raw > T::exp_mask )
        out.lane[i] = ieee::from_bits<F>(raw | ieee::to_bits(ieee::qnan_v<F>()));
      else
        out.lane[i] = mkbits::log_ns::__log<Base>(in.lane[i]);
    }
    return __builtin_bit_cast(V, out);
  }

  template<typename V>
  [[gnu::always_inline]] inline V
  __splat(elem_t<V> a) noexcept
  {
#if defined(__micron_arm_neon)
#if defined(__micron_arch_arm64)
    if constexpr ( sizeof(elem_t<V>) == 8 )
      return simd::neon::splat_f64(a);
    else
#endif
      return simd::neon::splat_f32(a);
#else
    if constexpr ( sizeof(elem_t<V>) == 8 )
      return simd::avx::splat_f64(a);
    else
      return simd::avx::splat_f32(a);
#endif
  }

  template<typename V>
  [[gnu::always_inline]] inline V
  __mul(V a, V b) noexcept
  {
#if defined(__micron_arm_neon)
    return simd::neon::mul(a, b);
#else
    if constexpr ( sizeof(elem_t<V>) == 8 )
      return simd::avx::mul_f64(a, b);
    else
      return simd::avx::mul_f32(a, b);
#endif
  }

  template<typename V>
  [[gnu::always_inline]] inline V
  __madd(V a, V b, V c) noexcept
  {
#if defined(__micron_arm_neon)
#if defined(__micron_arch_arm64)
    if constexpr ( sizeof(elem_t<V>) == 8 )
      return simd::neon::fma_f64(c, a, b);
    else
#endif
      return simd::neon::fma_f32(c, a, b);
#else
    if constexpr ( sizeof(elem_t<V>) == 8 )
      return simd::fma::fma_f64(a, b, c);
    else
      return simd::fma::fma_f32(a, b, c);
#endif
  }

// bsd system headers may define this name as a packing attribute
#pragma push_macro("__packed")
#undef __packed
  // truncate the chebyshev series for the quadratic remainder on plus or minus one third
  // evaluate pairs independently to expose both multiply add ports
  template<int Base, typename V>
  [[gnu::always_inline]] inline V
  __eval(V r, V k) noexcept
  {
    using F = elem_t<V>;
    constexpr bool single = sizeof(F) == sizeof(f32);
    namespace sf = mkbits::coeff::log_f32_data;
    namespace df = mkbits::coeff::log_f64_data;
    const auto c = [](usize i) {
      if constexpr ( single )
        return __splat<V>(sf::__packed[i]);
      else
        return __splat<V>(df::__packed[i]);
    };
#pragma pop_macro("__packed")
    const auto z = __mul(r, r);
    const auto w = __mul(z, z);
    const auto v = __mul(w, w);
    const auto block = [&](usize i) { return __madd(z, __madd(r, c(i + 3), c(i + 2)), __madd(r, c(i + 1), c(i))); };
    const auto low = __madd(w, block(4), block(0));
    V high;
    if constexpr ( single )
      high = __madd(r, c(9), c(8));
    else
      high = __madd(v, block(16), __madd(w, block(12), block(8)));
    const auto p = __madd(v, high, low);
    if constexpr ( Base == 2 ) return __madd(__madd(z, p, r), __splat<V>(F(0x1.71547652b82fep+0)), k);
    const auto m = __madd(z, p, r);
    const auto lo = __madd(k, __splat<V>(F(single ? sf::ln2_lo : df::ln2_lo)), m);
    const auto y = __madd(k, __splat<V>(F(single ? sf::ln2_hi : df::ln2_hi)), lo);
    if constexpr ( Base == 10 ) return __mul(y, __splat<V>(F(0x1.bcb7b1526e50ep-2)));
    return y;
  }

  // offset the exponent boundary to reduce the mantissa into two thirds through four thirds
  // for log one plus use the original input in the residual and scale by four to keep every factor normal
#if defined(__micron_x86_avx2) && defined(__micron_x86_fma)
  template<int Base, bool PlusOne>
  [[gnu::always_inline]] inline simd::f256
  __kernel(simd::f256 x) noexcept
  {
    namespace v = simd::avx;
    namespace i = simd::avx2;
    const auto one = v::splat_f32(1);
    const auto u = PlusOne ? v::add_f32(x, one) : x;
    const auto bits = v::cast_f32_to_i256(u);
    const auto bad = i::gt_i32(i::add_i32(bits, v::splat_i32(0x7f800000)), v::splat_i32(-0x01000001));
    const auto t = i::sub_i32(bits, v::splat_i32(0x3f2aaaab));
    const auto exponent = i::and_i256(t, v::splat_i32(-0x00800000));
    const auto k = v::convert_i32_to_f32(i::shr_arith_i32(t, 23));
    simd::f256 r;
    if constexpr ( PlusOne ) {
      const auto scale = v::cast_i256_to_f32(i::sub_i32(v::splat_i32(0x40800000), exponent));
      r = v::mul_f32(__madd(x, scale, v::sub_f32(scale, v::splat_f32(4))), v::splat_f32(0.25f));
    } else {
      r = v::sub_f32(v::cast_i256_to_f32(i::sub_i32(bits, exponent)), one);
    }
    auto y = __eval<Base>(r, k);
    if constexpr ( PlusOne ) y = v::blendv_f32(y, x, v::cmp_f32<_CMP_EQ_OQ>(u, one));
    if ( v::movemask_f32(v::cast_i256_to_f32(bad)) ) [[unlikely]]
      return __repair<Base>(u, y);
    return y;
  }

  template<int Base, bool PlusOne>
  [[gnu::always_inline]] inline simd::d256
  __kernel(simd::d256 x) noexcept
  {
    namespace v = simd::avx;
    namespace i = simd::avx2;
    const auto one = v::splat_f64(1);
    const auto u = PlusOne ? v::add_f64(x, one) : x;
    const auto bits = v::cast_f64_to_i256(u);
    const auto bad = i::gt_i32(i::add_i32(bits, v::splat_i32(0x7ff00000)), v::splat_i32(-0x00200001));
    const auto t = i::add_i64(bits, v::splat_i64(0x000aaaaaaaaaaaabLL));
    // encode the biased exponent in the low bits of a double with unit spacing
    const auto biased = i::or_i256(i::shr_i64(t, 52), v::splat_i64(0x4330000000000000LL));
    const auto k = v::sub_f64(v::cast_i256_to_f64(biased), v::splat_f64(0x1p52 + 1023));
    simd::d256 r;
    if constexpr ( PlusOne ) {
      const auto exponent = i::and_i256(t, v::splat_i64(-0x0010000000000000LL));
      const auto scale = v::cast_i256_to_f64(i::sub_i64(v::splat_i64(i64(0x8000000000000000ULL)), exponent));
      r = v::mul_f64(__madd(x, scale, v::sub_f64(scale, v::splat_f64(4))), v::splat_f64(0.25));
    } else {
      const auto mantissa = i::and_i256(t, v::splat_i64(0x000fffffffffffffLL));
      const auto m = i::add_i64(mantissa, v::splat_i64(0x3fe5555555555555LL));
      r = v::sub_f64(v::cast_i256_to_f64(m), one);
    }
    auto y = __eval<Base>(r, k);
    if constexpr ( PlusOne ) y = v::blendv_f64(y, x, v::cmp_f64<_CMP_EQ_OQ>(u, one));
    if ( v::movemask_f64(v::cast_i256_to_f64(bad)) ) [[unlikely]]
      return __repair<Base>(u, y);
    return y;
  }

  template<int Base, bool PlusOne>
  [[gnu::always_inline]] inline simd::f128
  __kernel(simd::f128 x) noexcept
  {
    namespace v = simd::avx;
    return v::cast_f32_to_lo128(__kernel<Base, PlusOne>(v::insert_f128_f32<1>(v::cast_lo128_to_f32(x), x)));
  }

  template<int Base, bool PlusOne>
  [[gnu::always_inline]] inline simd::d128
  __kernel(simd::d128 x) noexcept
  {
    namespace v = simd::avx;
    return v::cast_f64_to_lo128(__kernel<Base, PlusOne>(v::insert_f128_f64<1>(v::cast_lo128_to_f64(x), x)));
  }

#if defined(__micron_x86_avx512f)
  template<int Base, bool PlusOne, typename V>
    requires(sizeof(V) == 64)
  [[gnu::always_inline]] inline V
  __kernel(V x) noexcept
  {
    using half = micron::conditional_t<sizeof(elem_t<V>) == 4, simd::f256, simd::d256>;

    struct __pair {
      half lo, hi;
    };

    const auto h = __builtin_bit_cast(__pair, x);
    return __builtin_bit_cast(V, __pair{ __kernel<Base, PlusOne>(h.lo), __kernel<Base, PlusOne>(h.hi) });
  }
#endif

#elif defined(__micron_arm_neon)
  template<int Base, bool PlusOne>
  [[gnu::always_inline]] inline simd::f128
  __kernel(simd::f128 x) noexcept
  {
    namespace v = simd::neon;
    const auto one = v::splat_f32(1);
    const auto u = PlusOne ? v::add(x, one) : x;
    const auto bits = v::reinterpret_s32_from_f32(u);
    const auto check = __builtin_bit_cast(uint32x4_t, v::sub(bits, v::splat_i32(0x00800000)));
#if defined(__micron_arch_arm64)
    const auto bad = v::reduce_max(check) >= 0x7f000000u;
#else
    const auto mask = __builtin_bit_cast(int64x2_t, v::gt(check, v::splat_u32(0x7effffffu)));
    const auto bad = v::get_lane_i64<0>(mask) | v::get_lane_i64<1>(mask);
#endif
    const auto t = v::sub(bits, v::splat_i32(0x3f2aaaab));
    const auto exponent = v::and_(t, v::splat_i32(-0x00800000));
    const auto k = v::convert_i32_to_f32(v::shr_arith_i32<23>(t));
    simd::f128 r;
    if constexpr ( PlusOne ) {
      const auto scale = v::reinterpret_f32_from_s32(v::sub(v::splat_i32(0x40800000), exponent));
      r = v::mul(__madd(x, scale, v::sub(scale, v::splat_f32(4))), v::splat_f32(0.25f));
    } else {
      r = v::sub(v::reinterpret_f32_from_s32(v::sub(bits, exponent)), one);
    }
    auto y = __eval<Base>(r, k);
    if constexpr ( PlusOne ) y = v::select(v::eq(u, one), x, y);
    if ( bad ) [[unlikely]]
      return __repair<Base>(u, y);
    return y;
  }

#if defined(__micron_arch_arm64)
  template<int Base, bool PlusOne>
  [[gnu::always_inline]] inline simd::d128
  __kernel(simd::d128 x) noexcept
  {
    namespace v = simd::neon;
    const auto one = v::splat_f64(1);
    const auto u = PlusOne ? v::add(x, one) : x;
    const auto bits = v::reinterpret_s64_from_f64(u);
    const auto check = v::shr_arith_i64<52>(v::sub(bits, v::splat_i64(0x0010000000000000LL)));
    const auto bad = v::reduce_max(__builtin_bit_cast(uint32x4_t, check)) >= 2046u;
    const auto t = v::sub(bits, v::splat_i64(0x3fe5555555555555LL));
    const auto exponent = v::and_(t, v::splat_i64(-0x0010000000000000LL));
    const auto k = v::convert_i64_to_f64(v::shr_arith_i64<52>(t));
    simd::d128 r;
    if constexpr ( PlusOne ) {
      const auto scale = v::reinterpret_f64_from_s64(v::sub(v::splat_i64(0x4010000000000000LL), exponent));
      r = v::mul(__madd(x, scale, v::sub(scale, v::splat_f64(4))), v::splat_f64(0.25));
    } else {
      r = v::sub(v::reinterpret_f64_from_s64(v::sub(bits, exponent)), one);
    }
    auto y = __eval<Base>(r, k);
    if constexpr ( PlusOne ) y = v::select(v::eq(bits, v::splat_i64(0x3ff0000000000000LL)), x, y);
    if ( bad ) [[unlikely]]
      return __repair<Base>(u, y);
    return y;
  }
#endif
#endif
  }      // namespace __log_simd

#define __micron_log_packet(V)                                                                                                             \
  [[gnu::always_inline]] inline V log(V x) noexcept { return __log_simd::__kernel<0, false>(x); }                                          \
  [[gnu::always_inline]] inline V log2(V x) noexcept { return __log_simd::__kernel<2, false>(x); }                                         \
  [[gnu::always_inline]] inline V log10(V x) noexcept { return __log_simd::__kernel<10, false>(x); }                                       \
  [[gnu::always_inline]] inline V log1p(V x) noexcept { return __log_simd::__kernel<0, true>(x); }

  __micron_log_packet(simd::f128);
#if defined(__micron_arch_arm64) || defined(__micron_x86_avx2)
  __micron_log_packet(simd::d128);
#endif
#if defined(__micron_x86_avx2)
  __micron_log_packet(simd::f256);
  __micron_log_packet(simd::d256);
#endif
#if defined(__micron_x86_avx512f)
  __micron_log_packet(simd::f512);
  __micron_log_packet(simd::d512);
#endif
#undef __micron_log_packet
  }      // namespace mk
  }      // namespace math
}

__micron_diagnostic_pop
#endif
