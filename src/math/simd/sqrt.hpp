//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__arch.hpp"
#if defined(__micron_arch_wasm_any)
#include "../../bits/wasm/math/packed.hpp"
#else

#include "../../simd/aliases.hpp"
#include "../../simd/intrin.hpp"
#include "../../types.hpp"
#include "../ieee.hpp"
#include "../sqrt.hpp"
#include "_dispatch.hpp"

__micron_diagnostic_push __micron_diagnostic_ignored("-Wpedantic") __micron_diagnostic_ignored("-Wignored-attributes") namespace micron
{
  namespace math
  {
  namespace mk
  {

  template<packed_real V>
  [[gnu::cold, gnu::noinline]] inline V
  __rsqrt_special(V x) noexcept
  {
    struct packet {
      elem_t<V> values[lanes_v<V>];
    };
    auto lanes = __builtin_bit_cast(packet, x);
    for ( auto &v : lanes.values ) v = mkbits::sqrt_ns::rsqrt(v);
    return __builtin_bit_cast(V, lanes);
  }

#if defined(__micron_x86_avx2) && !defined(__micron_simd_generic)
  [[gnu::always_inline]] inline simd::d256
  sqrt(simd::d256 x) noexcept
  {
    return math::vsqrt(x);
  }

  [[gnu::always_inline]] inline simd::f256
  sqrt(simd::f256 x) noexcept
  {
    return math::vsqrt(x);
  }

  [[gnu::always_inline]] inline simd::f256
  rsqrt(simd::f256 x) noexcept
  {
    // bias positive normal encodings into a single signed interval
    const auto bits = simd::avx2::add_i32(simd::avx::cast_f32_to_i256(x), simd::avx::splat_i32(0x7f800000));
    const auto odd = simd::avx2::gt_i32(bits, simd::avx::splat_i32(-0x01000001));
    // TODO: benchmark combining the exception masks of two avx2 packets before a single movemask
    if ( simd::avx::movemask_f32(simd::avx::cast_i256_to_f32(odd)) ) [[unlikely]] {
#if defined(__micron_fast_math)
      return __rsqrt_special(x);
#else
      const auto root = simd::avx::andnot_f32(simd::avx::splat_f32(-0.0f), math::vsqrt(x));
      return simd::avx::div_f32(simd::avx::splat_f32(1.0f), root);
#endif
    }
    const auto r = simd::avx::rsqrt_f32(x);
    const auto xr = simd::avx::mul_f32(x, r);
    const auto half_r = simd::avx::mul_f32(simd::avx::splat_f32(0.5f), r);
#if defined(__micron_x86_fma)
    const auto residual = simd::fma::fnma_f32(xr, r, simd::avx::splat_f32(1.0f));
    return simd::fma::fma_f32(half_r, residual, r);
#else
    const auto t = simd::avx::sub_f32(simd::avx::splat_f32(1.5f), simd::avx::mul_f32(hw::fp_barrier(xr), half_r));
    return simd::avx::mul_f32(r, t);
#endif
  }

  [[gnu::always_inline]] inline simd::d256
  rsqrt(simd::d256 x) noexcept
  {
    const auto mag = simd::avx::cast_i256_to_f64(simd::avx::splat_i64(0x7fffffffffffffffLL));
    return simd::avx::div_f64(simd::avx::splat_f64(1.0), simd::avx::and_f64(mag, math::vsqrt(x)));
  }
#endif

#if defined(__micron_x86_sse2) && !defined(__micron_simd_generic)
  [[gnu::always_inline]] inline simd::d128
  sqrt(simd::d128 x) noexcept
  {
    return math::vsqrt(x);
  }

  [[gnu::always_inline]] inline simd::f128
  sqrt(simd::f128 x) noexcept
  {
    return math::vsqrt(x);
  }

  [[gnu::always_inline]] inline simd::f128
  rsqrt(simd::f128 x) noexcept
  {
    const auto bits = simd::sse::add_i32(simd::sse::cast_f32_to_i128(x), simd::sse::splat_i32(0x7f800000));
    const auto odd = simd::sse::gt_i32(bits, simd::sse::splat_i32(-0x01000001));
    if ( simd::sse::movemask_f32(simd::sse::cast_i128_to_f32(odd)) ) [[unlikely]] {
#if defined(__micron_fast_math)
      return __rsqrt_special(x);
#else
      const auto root = simd::sse::andnot_f32(simd::sse::splat_f32(-0.0f), math::vsqrt(x));
      return simd::sse::div_f32(simd::sse::splat_f32(1.0f), root);
#endif
    }
    return hw::__rsqrt_fast_ps(x);
  }

  [[gnu::always_inline]] inline simd::d128
  rsqrt(simd::d128 x) noexcept
  {
    const auto mag = simd::sse::cast_i128_to_f64(simd::sse::splat_i64(0x7fffffffffffffffLL));
    return simd::sse::div_f64(simd::sse::splat_f64(1.0), simd::sse::and_f64(mag, math::vsqrt(x)));
  }
#endif

#if defined(__micron_arch_arm_any) && defined(__micron_arm_neon)

  [[gnu::always_inline]] inline bool
  __sqrt_special(simd::f128 x) noexcept
  {
    const auto bits = simd::neon::sub(simd::neon::reinterpret_u32_from_f32(x), simd::neon::splat_u32(0x00800000u));
#if defined(__micron_arch_arm64)
    return simd::neon::reduce_max(bits) >= 0x7f000000u;
#else
    const auto odd = simd::neon::reinterpret_s32_from_u32(simd::neon::ge(bits, simd::neon::splat_u32(0x7f000000u)));
    return (simd::neon::get_lane_i32<0>(odd) | simd::neon::get_lane_i32<1>(odd) | simd::neon::get_lane_i32<2>(odd)
            | simd::neon::get_lane_i32<3>(odd)) != 0;
#endif
  }

  [[gnu::always_inline]] inline simd::f128
  __rsqrt_normal(simd::f128 x) noexcept
  {
    auto r = simd::neon::rsqrt_est(x);
    for ( int i = 0; i < 2; ++i ) r = simd::neon::mul(r, simd::neon::rsqrt_step(simd::neon::mul(x, r), r));
    return r;
  }

#if defined(__micron_arch_arm64) || (defined(__micron_arm_arch_version) && __micron_arm_arch_version >= 8)
  [[gnu::always_inline]] inline simd::f128
  sqrt(simd::f128 x) noexcept
  {
    return math::vsqrt(x);
  }
#else

  [[gnu::flatten]] inline simd::f128
  __sqrt_f128_scalar(simd::f128 x) noexcept
  {
    const f32 r[4] = {
      mkbits::sqrt_ns::sqrt<f32>(simd::neon::get_lane_f32<0>(x)),
      mkbits::sqrt_ns::sqrt<f32>(simd::neon::get_lane_f32<1>(x)),
      mkbits::sqrt_ns::sqrt<f32>(simd::neon::get_lane_f32<2>(x)),
      mkbits::sqrt_ns::sqrt<f32>(simd::neon::get_lane_f32<3>(x)),
    };
    return simd::neon::load_f32(r);
  }

  [[gnu::always_inline]] inline simd::f128
  sqrt(simd::f128 x) noexcept
  {
    if ( __sqrt_special(x) ) [[unlikely]]
      return __sqrt_f128_scalar(x);
    return simd::neon::mul(x, __rsqrt_normal(x));
  }
#endif

#if defined(__micron_arch_arm64)
  [[gnu::always_inline]] inline simd::d128
  sqrt(simd::d128 x) noexcept
  {
    return math::vsqrt(x);
  }
#endif

  [[gnu::always_inline]] inline simd::f128
  rsqrt(simd::f128 x) noexcept
  {
    if ( __sqrt_special(x) ) [[unlikely]]
      return __rsqrt_special(x);
    return __rsqrt_normal(x);
  }

#if defined(__micron_arch_arm64)
  [[gnu::always_inline]] inline simd::d128
  rsqrt(simd::d128 x) noexcept
  {
    return simd::neon::div(simd::neon::splat_f64(1.0), simd::neon::abs(math::vsqrt(x)));
  }
#endif

#endif

#if defined(__micron_x86_avx512f) && !defined(__micron_simd_generic)
  [[gnu::always_inline]] inline simd::d512
  sqrt(simd::d512 x) noexcept
  {
    return math::vsqrt(x);
  }

  [[gnu::always_inline]] inline simd::f512
  sqrt(simd::f512 x) noexcept
  {
    return math::vsqrt(x);
  }

  [[gnu::always_inline]] inline simd::f512
  rsqrt(simd::f512 x) noexcept
  {
    const auto bits = simd::avx512::add_i32(simd::avx512::cast_f32_to_i512(x), simd::avx512::splat_i32(0x7f800000));
    if ( simd::avx512::gt_mask_i32(bits, simd::avx512::splat_i32(-0x01000001)) ) [[unlikely]]
      return __rsqrt_special(x);
    const auto r = simd::avx512::rsqrt14_f32(x);
    const auto xr = hw::fp_barrier(simd::avx512::mul_f32(x, r));
    const auto half_r = simd::avx512::mul_f32(simd::avx512::splat_f32(0.5f), r);
    return simd::avx512::mul_f32(r, simd::avx512::sub_f32(simd::avx512::splat_f32(1.5f), simd::avx512::mul_f32(xr, half_r)));
  }

  [[gnu::always_inline]] inline simd::d512
  rsqrt(simd::d512 x) noexcept
  {
    const auto bits = simd::avx512::add_i64(simd::avx512::cast_f64_to_i512(x), simd::avx512::splat_i64(0x7ff0000000000000LL));
    if ( simd::avx512::gt_mask_i64(bits, simd::avx512::splat_i64(-0x0020000000000001LL)) ) [[unlikely]]
      return __rsqrt_special(x);
    simd::d512 r = simd::avx512::rsqrt14_f64(x);

    const simd::d512 half = simd::avx512::splat_f64(0.5);
    const simd::d512 three_h = simd::avx512::splat_f64(1.5);
    for ( int i = 0; i < 2; ++i ) {
      const auto xr = hw::fp_barrier(simd::avx512::mul_f64(x, r));
      const auto half_r = simd::avx512::mul_f64(half, r);
      r = simd::avx512::mul_f64(r, simd::avx512::sub_f64(three_h, simd::avx512::mul_f64(xr, half_r)));
    }
    return r;
  }
#endif

#if !defined(__micron_simd_generic) && (defined(__micron_x86_sse2) || defined(__micron_arm_neon))
  template<typename F, typename I>
  [[gnu::always_inline]] inline I
  __cbrt_seed(I mag) noexcept
  {
    namespace impl = mkbits::sqrt_ns::__cbrt_impl;
#if defined(__micron_x86_sse2)
    // multiply only the high word of each lane to avoid full width packed multiplication
    if constexpr ( sizeof(I) == 16 ) {
      const auto a = bits::bit_cast<simd::i128>(mag);
      if constexpr ( sizeof(F) == 4 )
        return impl::bias<F> - bits::bit_cast<I>(simd::sse::madd_i16(a, simd::sse::splat_i32(0x55550000)));
      else
        return impl::bias<F> - bits::bit_cast<I>(simd::sse::mul_2x32_to_2x64_u(simd::sse::shr_i64(a, 32), simd::sse::splat_i32(0x55555555)));
    }
#endif
#if defined(__micron_x86_avx2)
    if constexpr ( sizeof(I) == 32 ) {
      const auto a = bits::bit_cast<simd::i256>(mag);
      if constexpr ( sizeof(F) == 4 )
        return impl::bias<F> - bits::bit_cast<I>(simd::avx2::madd_i16(a, simd::avx::splat_i32(0x55550000)));
      else
        return impl::bias<F> - bits::bit_cast<I>(simd::avx2::mul_2x32_to_2x64_u(simd::avx2::shr_i64(a, 32), simd::avx::splat_i32(0x55555555)));
    }
#endif
#if defined(__micron_x86_avx512bw) && defined(__micron_x86_avx512dq) && defined(__micron_x86_avx512vl)
    if constexpr ( sizeof(I) == 64 ) {
      namespace v = simd::avx512;
      const auto a = bits::bit_cast<simd::i512>(mag);
      if constexpr ( sizeof(F) == 4 )
        return impl::bias<F> - bits::bit_cast<I>(v::madd_i16(a, v::splat_i32(0x55550000)));
      else
        return impl::bias<F> - bits::bit_cast<I>(v::mul_2x32_to_2x64_u(v::shr_i64(a, 32), v::splat_i32(0x55555555)));
    }
#endif
#if defined(__micron_arch_arm64) && defined(__micron_arm_neon)
    if constexpr ( sizeof(F) == 8 ) {
      const auto high = simd::neon::narrow(bits::bit_cast<decltype(simd::neon::splat_u64(0))>(mag >> 32));
      return impl::bias<F> - bits::bit_cast<I>(simd::neon::mul_long(high, simd::neon::splat_h_u32(0x55555555)));
    }
#endif
    return impl::seed<F>(mag);
  }

  template<packed_real V, typename Mask>
  [[gnu::noinline, gnu::cold]] inline V
  __cbrt_repair(V x, V y, Mask odd) noexcept
  {
    for ( usize i = 0; i < lanes_v<V>; ++i )
      if ( odd[i] ) y[i] = mkbits::sqrt_ns::__cbrt_impl::special(x[i]);
    return y;
  }

  template<typename Mask>
  [[gnu::always_inline]] inline bool
  __cbrt_any(Mask odd) noexcept
  {
#if defined(__micron_x86_sse2)
    if constexpr ( sizeof(Mask) == 16 ) return simd::sse::movemask_i8(bits::bit_cast<simd::i128>(odd)) != 0;
#endif
#if defined(__micron_x86_avx2)
    if constexpr ( sizeof(Mask) == 32 ) return simd::avx2::movemask_i8(bits::bit_cast<simd::i256>(odd)) != 0;
#endif
#if defined(__micron_arch_arm64) && defined(__micron_arm_neon)
    return simd::neon::reduce_max(bits::bit_cast<decltype(simd::neon::splat_u32(0))>(odd)) != 0;
#endif
    auto flags = odd[0];
    for ( usize i = 1; i < sizeof(Mask) / sizeof(odd[0]); ++i ) flags |= odd[i];
    return flags != 0;
  }

  template<packed_real V>
  [[nodiscard, gnu::always_inline]] inline V
  cbrt(V x) noexcept
  {
    using F = micron::conditional_t<sizeof(elem_t<V>) == 4, float, double>;
    using T = ieee::traits<F>;
    using U = typename T::uint_type;
    typedef U I __attribute__((vector_size(sizeof(V))));
    typedef micron::make_signed_t<U> S __attribute__((vector_size(sizeof(V))));
    const I raw = bits::bit_cast<I>(x);
    const I mag = raw & ~T::sign_mask;
    // adding one exponent unit moves infinities and nans into the signed negative range
    const auto odd = bits::bit_cast<S>(mag + T::implicit_one) < micron::make_signed_t<U>(T::implicit_one * 2);
    const V safe = bits::bit_cast<V>(raw & ~bits::bit_cast<I>(odd));
    const V seed = bits::bit_cast<V>(__cbrt_seed<F>(mag) | (raw & T::sign_mask));
    const V root = mkbits::sqrt_ns::__cbrt_impl::refine<F>(safe, seed);
    if ( __cbrt_any(odd) ) [[unlikely]] return __cbrt_repair(x, root, odd);
    return root;
  }
#endif

  };      // namespace mk
  };      // namespace math
};      // namespace micron

__micron_diagnostic_pop
#endif      // __micron_arch_wasm_any
