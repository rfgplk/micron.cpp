//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../bits/__arch.hpp"
#include "../../ieee.hpp"

#if defined(__micron_optimizing) && !defined(__micron_simd_generic) && !defined(MICRON_NO_SIMD)
#if defined(__micron_x86_sse2) || defined(__micron_arm_neon)
#include "../../../simd/aliases.hpp"
#include "../../../simd/types.hpp"
#elif defined(__micron_wasm_simd128)
#include "../../../simd/types.hpp"
#endif
#endif

namespace micron::math::splines::__impl_splines_bits
{
template<ieee754_floating F> inline constexpr usize search_lanes = 0;

#if defined(__micron_optimizing) && !defined(__micron_simd_generic) && !defined(MICRON_NO_SIMD)
#if defined(__micron_x86_avx2) || defined(__micron_x86_sse2) || defined(__micron_arm_neon) || defined(__micron_wasm_simd128)
template<ieee754_floating F>
inline constexpr usize packet_lanes =
#if defined(__micron_x86_avx2)
    32 / sizeof(F);
#else
    16 / sizeof(F);
#endif

template<ieee754_floating F>
  requires(sizeof(F) == 4
#if !defined(__micron_arch_arm32)
           || sizeof(F) == 8
#endif
           )
inline constexpr usize search_lanes<F> = packet_lanes<F>;

template<bool Broadcast, ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline u32
ordered_mask(const F *xs, F x) noexcept
{
#if defined(__micron_x86_avx2)
  if constexpr ( sizeof(F) == 4 ) {
    const auto *p = reinterpret_cast<const float *>(xs);
    const auto rhs = Broadcast ? simd::avx::splat_f32(float(x)) : simd::avx::loadu_f32(p + 1);
    return simd::avx::movemask_f32(simd::avx::cmp_f32<18>(simd::avx::loadu_f32(p), rhs));
  } else {
    const auto *p = reinterpret_cast<const double *>(xs);
    const auto rhs = Broadcast ? simd::avx::splat_f64(double(x)) : simd::avx::loadu_f64(p + 1);
    return simd::avx::movemask_f64(simd::avx::cmp_f64<18>(simd::avx::loadu_f64(p), rhs));
  }
#elif defined(__micron_x86_sse2)
  if constexpr ( sizeof(F) == 4 ) {
    const auto *p = reinterpret_cast<const float *>(xs);
    const auto rhs = Broadcast ? simd::sse::splat_f32(float(x)) : simd::sse::loadu_f32(p + 1);
    return simd::sse::movemask_f32(simd::sse::le_f32(simd::sse::loadu_f32(p), rhs));
  } else {
    const auto *p = reinterpret_cast<const double *>(xs);
    const auto rhs = Broadcast ? simd::sse::splat_f64(double(x)) : simd::sse::loadu_f64(p + 1);
    return simd::sse::movemask_f64(simd::sse::le_f64(simd::sse::loadu_f64(p), rhs));
  }
#elif defined(__micron_arm_neon)
  if constexpr ( sizeof(F) == 4 ) {
    const auto *p = reinterpret_cast<const float *>(xs);
    const auto rhs = Broadcast ? simd::neon::splat_f32(float(x)) : simd::neon::load_f32(p + 1);
    return simd::neon_movemask_f32(simd::neon::reinterpret_f32_from_u32(simd::neon::le(simd::neon::load_f32(p), rhs)));
  }
#if defined(__micron_arch_arm64)
  else {
    const auto *p = reinterpret_cast<const double *>(xs);
    const auto rhs = Broadcast ? simd::neon::splat_f64(double(x)) : simd::neon::load_f64(p + 1);
    return simd::neon_movemask_f64(simd::neon::reinterpret_f64_from_u64(simd::neon::le(simd::neon::load_f64(p), rhs)));
  }
#endif
#elif defined(__micron_wasm_simd128)
  using V = typename simd::__wasm_native<F>::type;
  V lhs, rhs;
  __builtin_memcpy(&lhs, xs, sizeof(V));
  if constexpr ( Broadcast )
    rhs = V{} + x;
  else
    __builtin_memcpy(&rhs, xs + 1, sizeof(V));
  if constexpr ( sizeof(F) == 4 )
    return __builtin_wasm_bitmask_i32x4(__builtin_bit_cast(simd::i128, lhs <= rhs));
  else
    return __builtin_wasm_bitmask_i64x2(__builtin_bit_cast(typename simd::__wasm_native<long long>::type, lhs <= rhs));
#endif
}
#endif
#endif
}      // namespace micron::math::splines::__impl_splines_bits
