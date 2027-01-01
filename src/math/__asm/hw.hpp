//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__arch.hpp"
#include "../../concepts.hpp"
#include "../../simd/aliases.hpp"
#include "../../simd/intrin.hpp"
#include "../../simd/types.hpp"
#include "../../types.hpp"
#include "../ieee.hpp"
#if defined(__micron_arch_wasm_any)
#include "../../bits/wasm/math/real.hpp"
#endif

namespace micron
{
namespace math
{
namespace hw
{

// the consteval body of sqrt_ss/sqrt_sd wherever __builtin_sqrt* is not a constant expression, so
// it has to be the correctly-rounded root the hardware arms below deliver, over the whole range
template<typename F>
[[nodiscard]] inline constexpr F
__constexpr_sqrt(F x) noexcept
{
  if ( x == F(0) or x == F(1) ) return x;
  if ( !(x > F(0)) ) return x == x ? ieee::qnan_v<F>(0) : x;
  if ( x >= ieee::inf_v<F>() ) return x;

  constexpr bool single = sizeof(F) == sizeof(f32);
  int e = 0;
  F v = x;
  for ( int i = 0; i < 20 && v >= F(0x1p+64); ++i ) {
    v *= F(0x1p-64);
    e += 32;
  }
  for ( int i = 0; i < 32 && v >= F(4); ++i ) {
    v *= F(0.25);
    e += 1;
  }
  for ( int i = 0; i < 20 && v < F(0x1p-64); ++i ) {
    v *= F(0x1p+64);
    e -= 32;
  }
  for ( int i = 0; i < 32 && v < F(1); ++i ) {
    v *= F(4);
    e -= 1;
  }

  F r = v;
  for ( int i = 0; i < (single ? 20 : 40); ++i ) {
    const F next = (r + v / r) * F(0.5);
    if ( next == r ) break;
    r = next;
  }

  // heron settles on either neighbour of the root
  const F split = single ? F(0x1p12) + F(1) : F(0x1p27) + F(1);
  const F u = single ? F(0x1p-23) : F(0x1p-52);      // ulp of [1, 2), which is where r lives
  const F c = split * r;
  const F rh = c - (c - r);
  const F rl = r - rh;
  const F t = ((v - rh * rh) - (rh * rl + rh * rl)) - rl * rl;
  const F h = u * u * F(0.25);
  if ( t - r * u > h )
    r += u;
  else if ( t + r * u < h )
    r -= u;

  for ( int i = 0; i < e; ++i ) r *= F(2);
  for ( int i = 0; i > e; --i ) r *= F(0.5);
  return r;
}

template<typename F>
[[nodiscard, gnu::always_inline]] inline constexpr F
fp_barrier(F x) noexcept
{
  if consteval {
    return x;
  }
#if __micron_has_builtin(__builtin_assoc_barrier)
  return __builtin_assoc_barrier(x);
#else
  volatile F v = x;
  return v;
#endif
}

[[nodiscard, gnu::always_inline]] inline constexpr f32
sqrt_ss(f32 x) noexcept
{
  if consteval {
#if defined(__micron_compiler_gcc)
    return f32(__builtin_sqrtf(x));
#else
    return __constexpr_sqrt(x);
#endif
  }
#if defined(__micron_arch_wasm_any)
  return micron::wasm::math::sqrt(x);
#elif defined(__micron_arch_x86_any) && defined(__micron_x86_sse)
  f32 r;
  // Keep scalar square roots in AVX code from forcing a transition to legacy SSE.
#if defined(__micron_x86_avx)
  __asm__("vsqrtss %1, %1, %0" : "=x"(r) : "x"(x));
#else
  __asm__("sqrtss %1, %0" : "=x"(r) : "x"(x));
#endif
  return r;
#elif defined(__micron_arch_x86_any) && defined(__micron_flt_eval_method) && __micron_flt_eval_method == 2
  f32 r;
  __asm__("fsqrt" : "=t"(r) : "0"(x));
  return r;
#elif defined(__micron_arch_arm64) && defined(__micron_arm_neon)
  return simd::neon::get_lane_f32<0>(simd::neon::sqrt(simd::neon::splat_f32(x)));
#elif defined(__micron_arch_arm32) && defined(__micron_arm_neon)
  f32 r;
  __asm__("vsqrt.f32 %0, %1" : "=t"(r) : "t"(x));
  return r;
#elif defined(__micron_arch_arm32) && !defined(__micron_arm_fp)
  // no FPU at all, so the #else would call sqrtf
  return __constexpr_sqrt(x);
#else
  return f32(__builtin_sqrtf(x));
#endif
}

[[nodiscard, gnu::always_inline]] inline constexpr f64
sqrt_sd(f64 x) noexcept
{
  if consteval {
#if defined(__micron_compiler_gcc)
    return f64(__builtin_sqrt(x));
#else
    return __constexpr_sqrt(x);
#endif
  }
#if defined(__micron_arch_wasm_any)
  return micron::wasm::math::sqrt(x);
#elif defined(__micron_arch_x86_any) && defined(__micron_x86_sse2)
  f64 r;
#if defined(__micron_x86_avx)
  __asm__("vsqrtsd %1, %1, %0" : "=x"(r) : "x"(x));
#else
  __asm__("sqrtsd %1, %0" : "=x"(r) : "x"(x));
#endif
  return r;
#elif defined(__micron_arch_x86_any) && defined(__micron_flt_eval_method) && __micron_flt_eval_method == 2
  // same as sqrt_ss
  f64 r;
  __asm__("fsqrt" : "=t"(r) : "0"(x));
  return r;
#elif defined(__micron_arch_arm64) && defined(__micron_arm_neon)
  return simd::neon::get_lane_f64<0>(simd::neon::sqrt(simd::neon::splat_f64(x)));
#elif defined(__micron_arch_arm32) && defined(__micron_arm_neon)
  f64 r;
  __asm__("vsqrt.f64 %P0, %P1" : "=w"(r) : "w"(x));
  return r;
#elif defined(__micron_arch_arm32) && !defined(__micron_arm_fp)
  // same as sqrt_ss
  return __constexpr_sqrt(x);
#else
  return f64(__builtin_sqrt(x));
#endif
}

template<typename F>
[[nodiscard, gnu::always_inline]] inline constexpr F
sqrt(F x) noexcept
{
#if defined(__micron_arch_wasm_any)
  if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::sqrt(x);
#endif
  if constexpr ( sizeof(F) == sizeof(f32) )
    return F(sqrt_ss(f32(x)));
  else
    return F(sqrt_sd(f64(x)));
}

[[nodiscard, gnu::always_inline]] inline constexpr f32
rsqrt_approx_ss(f32 x) noexcept
{
  if consteval {
    return 1.0f / __constexpr_sqrt(x);
  }
#if defined(__micron_arch_x86_any) && defined(__micron_x86_sse)
  f32 r;
#if defined(__micron_x86_avx)
  __asm__("vrsqrtss %1, %1, %0" : "=x"(r) : "x"(x));
#else
  __asm__("rsqrtss %1, %0" : "=x"(r) : "x"(x));
#endif
  return r;
#elif defined(__micron_arch_arm_any) && defined(__micron_arm_neon)
  return simd::neon::get_lane_f32<0>(simd::neon::rsqrt_est(simd::neon::splat_f32(x)));
#else
  return 1.0f / sqrt_ss(x);
#endif
}

#if defined(__micron_compiler_clang) && defined(__micron_fast_math) && !defined(__micron_arch_arm32)
#pragma float_control(precise, on, push)

// keep clang from substituting reciprocal estimates for packed roots
template<typename V>
[[nodiscard, gnu::always_inline]] inline V
__sqrt_exact(V x) noexcept
{
  return __builtin_elementwise_sqrt(x);
}
#endif

[[nodiscard, gnu::always_inline]] inline constexpr f32
__rsqrt_fast_ss(f32 x) noexcept
{
  if consteval {
    return 1.0f / sqrt_ss(x);
  }
#if defined(__micron_x86_sse)
  const f32 r = rsqrt_approx_ss(x);
  // the two independent products stay normal over the full input range
#if defined(__micron_x86_fma)
  return __builtin_fmaf(0.5f * r, __builtin_fmaf(-(x * r), r, 1.0f), r);
#else
  return r * (1.5f - fp_barrier(x * r) * (0.5f * r));
#endif
#elif defined(__micron_arm_neon)
  const auto a = simd::neon::splat_f32(x);
  auto r = simd::neon::rsqrt_est(a);
  for ( int i = 0; i < 2; ++i ) r = simd::neon::mul(r, simd::neon::rsqrt_step(simd::neon::mul(a, r), r));
  return simd::neon::get_lane_f32<0>(r);
#else
  return 1.0f / sqrt_ss(x);
#endif
}

#if defined(__micron_x86_sse2) && !defined(__micron_simd_generic)
[[nodiscard, gnu::always_inline]] inline simd::f128
__rsqrt_fast_ps(simd::f128 x) noexcept
{
  const auto r = simd::sse::rsqrt_f32(x);
  const auto xr = simd::sse::mul_f32(x, r);
  const auto half_r = simd::sse::mul_f32(simd::sse::splat_f32(0.5f), r);
#if defined(__micron_x86_fma)
  const auto residual = simd::fma::fnma_f32(xr, r, simd::sse::splat_f32(1.0f));
  return simd::fma::fma_f32(half_r, residual, r);
#else
  const auto t = simd::sse::sub_f32(simd::sse::splat_f32(1.5f), simd::sse::mul_f32(fp_barrier(xr), half_r));
  return simd::sse::mul_f32(r, t);
#endif
}
#endif

#if defined(__micron_arch_amd64) && defined(__micron_x86_fma)
[[nodiscard, gnu::always_inline]] inline f64
__rsqrt_fast_sd(f64 x) noexcept
{
  // NOTE: the caller guarantees that the float seed is normal
  const f64 r = f64(rsqrt_approx_ss(f32(x)));
  const f64 t = __builtin_fma(-(x * r), r, 1.0);
  // five binomial terms suffice when the residual is below one thousandth
  const f64 w = t * t;
  const f64 lo = __builtin_fma(t, 0.375, 0.5);
  const f64 hi = __builtin_fma(t, 0.2734375, 0.3125);
  const f64 p = __builtin_fma(w, __builtin_fma(w, 0.24609375, hi), lo);
  return __builtin_fma(t * r, p, r);
}
#endif

#if defined(__micron_compiler_clang) && defined(__micron_fast_math) && !defined(__micron_arch_arm32)
#pragma float_control(pop)
#endif

[[nodiscard, gnu::always_inline]] inline constexpr f32
fmadd_ss(f32 a, f32 b, f32 c) noexcept
{
  if consteval {
    // clang SOMEHOW doesn't support fma for constexprs?!?!
#if defined(__micron_compiler_gcc)
    return f32(__builtin_fmaf(a, b, c));
#else
    return f32(a * b + c);
#endif
  }
#if defined(__micron_x86_fma)
  f32 r = c;
  __asm__("vfmadd231ss %2, %1, %0" : "+x"(r) : "x"(a), "x"(b));
  return r;
#elif defined(__micron_arch_arm64) && defined(__micron_arm_neon)
  return __builtin_fmaf(a, b, c);      // emits scalar fmadd on arm64; matches the consteval path
#elif defined(__micron_arch_arm32) && defined(__micron_arm_fma) && defined(__micron_arm_neon)
  f32 r = c;
  __asm__("vfma.f32 %0, %1, %2" : "+t"(r) : "t"(a), "t"(b));
  return r;
#elif defined(__micron_arch_arm32) && defined(__micron_arm_neon)
  // cortex a8 (armv7/neon) has no hardware FMA, do vmla.f32
  f32 r = c;
  __asm__("vmla.f32 %0, %1, %2" : "+t"(r) : "t"(a), "t"(b));
  return r;
#else
  return f32(__builtin_fmaf(a, b, c));
#endif
}

[[nodiscard, gnu::always_inline]] inline constexpr f64
fmadd_sd(f64 a, f64 b, f64 c) noexcept
{
  if consteval {
#if defined(__micron_compiler_gcc)
    return f64(__builtin_fma(a, b, c));
#else
    return f64(a * b + c);
#endif
  }
#if defined(__micron_x86_fma)
  f64 r = c;
  __asm__("vfmadd231sd %2, %1, %0" : "+x"(r) : "x"(a), "x"(b));
  return r;
#elif defined(__micron_arch_arm64) && defined(__micron_arm_neon)
  return __builtin_fma(a, b, c);      // emits scalar fmadd on arm64; matches the consteval path
#elif defined(__micron_arch_arm32) && defined(__micron_arm_fma)
  f64 r = c;
  __asm__("vfma.f64 %P0, %P1, %P2" : "+w"(r) : "w"(a), "w"(b));
  return r;
#elif defined(__micron_arch_arm32) && defined(__micron_arm_neon)
  f64 r = c;
  __asm__("vmla.f64 %P0, %P1, %P2" : "+w"(r) : "w"(a), "w"(b));
  return r;
#else
  return f64(__builtin_fma(a, b, c));
#endif
}

// NOTE: use only for polynomials that tolerate separate rounding of the product
[[nodiscard, gnu::always_inline]] inline constexpr f64
__madd_sd(f64 a, f64 b, f64 c) noexcept
{
#if defined(__micron_arch_amd64) && defined(__micron_x86_fma)
  if consteval {
    return fmadd_sd(a, b, c);
  }
  return __builtin_fma(a, b, c);
#elif defined(__micron_hw_fma)
  return fmadd_sd(a, b, c);
#else
  return a * b + c;
#endif
}

template<typename F>
[[nodiscard, gnu::always_inline]] inline constexpr F
fmadd(F a, F b, F c) noexcept
{
#if defined(__micron_arch_wasm_any)
  if constexpr ( sizeof(F) == 16 ) return micron::wasm::math::fma(a, b, c);
#endif
  if constexpr ( sizeof(F) == sizeof(f32) )
    return F(fmadd_ss(f32(a), f32(b), f32(c)));
  else
    return F(fmadd_sd(f64(a), f64(b), f64(c)));
}

// current modes are
//  0 = nearest (IEEE round-to-even)
//  1 = down    (toward -inf)
//  2 = up      (toward +inf)
//  3 = trunc   (toward zero)

template<int Mode>
[[nodiscard, gnu::always_inline]] inline constexpr f32
round_ss(f32 x) noexcept
{
  static_assert(Mode >= 0 && Mode < 4, "round mode must be 0..3");
  if consteval {
    if constexpr ( Mode == 0 )
      return f32(__builtin_nearbyintf(x));
    else if constexpr ( Mode == 1 )
      return f32(__builtin_floorf(x));
    else if constexpr ( Mode == 2 )
      return f32(__builtin_ceilf(x));
    else
      return f32(__builtin_truncf(x));
  }
#if defined(__micron_arch_x86_any) && defined(__micron_x86_sse4_1)
  f32 r;
  if constexpr ( Mode == 0 )
    __asm__("roundss $0, %1, %0" : "=x"(r) : "x"(x));
  else if constexpr ( Mode == 1 )
    __asm__("roundss $1, %1, %0" : "=x"(r) : "x"(x));
  else if constexpr ( Mode == 2 )
    __asm__("roundss $2, %1, %0" : "=x"(r) : "x"(x));
  else
    __asm__("roundss $3, %1, %0" : "=x"(r) : "x"(x));
  return r;
#elif defined(__micron_arch_arm64) && defined(__micron_arm_neon)
  if constexpr ( Mode == 0 )
    return simd::neon::get_lane_f32<0>(simd::neon::rint(simd::neon::splat_f32(x)));
  else if constexpr ( Mode == 1 )
    return simd::neon::get_lane_f32<0>(simd::neon::floor(simd::neon::splat_f32(x)));
  else if constexpr ( Mode == 2 )
    return simd::neon::get_lane_f32<0>(simd::neon::ceil(simd::neon::splat_f32(x)));
  else
    return simd::neon::get_lane_f32<0>(simd::neon::trunc(simd::neon::splat_f32(x)));
#elif defined(__micron_arch_arm32) && defined(__micron_arm_neon) && defined(__micron_arm_directed_rounding)
  if constexpr ( Mode == 0 )
    return simd::neon::get_lane_f32<0>(simd::neon::rint(simd::neon::splat_f32(x)));
  else if constexpr ( Mode == 1 )
    return simd::neon::get_lane_f32<0>(simd::neon::floor(simd::neon::splat_f32(x)));
  else if constexpr ( Mode == 2 )
    return simd::neon::get_lane_f32<0>(simd::neon::ceil(simd::neon::splat_f32(x)));
  else
    return simd::neon::get_lane_f32<0>(simd::neon::trunc(simd::neon::splat_f32(x)));
#elif defined(__micron_arch_arm32) && defined(__micron_arm_directed_rounding)
  f32 r;
  if constexpr ( Mode == 0 )
    __asm__("vrintn.f32 %0, %1" : "=t"(r) : "t"(x));
  else if constexpr ( Mode == 1 )
    __asm__("vrintm.f32 %0, %1" : "=t"(r) : "t"(x));
  else if constexpr ( Mode == 2 )
    __asm__("vrintp.f32 %0, %1" : "=t"(r) : "t"(x));
  else
    __asm__("vrintz.f32 %0, %1" : "=t"(r) : "t"(x));
  return r;
#else
  if constexpr ( Mode == 0 )
    return f32(__builtin_nearbyintf(x));
  else if constexpr ( Mode == 1 )
    return f32(__builtin_floorf(x));
  else if constexpr ( Mode == 2 )
    return f32(__builtin_ceilf(x));
  else
    return f32(__builtin_truncf(x));
#endif
}

template<int Mode>
[[nodiscard, gnu::always_inline]] inline constexpr f64
round_sd(f64 x) noexcept
{
  static_assert(Mode >= 0 && Mode < 4, "round mode must be 0..3");
  if consteval {
    if constexpr ( Mode == 0 )
      return f64(__builtin_nearbyint(x));
    else if constexpr ( Mode == 1 )
      return f64(__builtin_floor(x));
    else if constexpr ( Mode == 2 )
      return f64(__builtin_ceil(x));
    else
      return f64(__builtin_trunc(x));
  }
#if defined(__micron_arch_x86_any) && defined(__micron_x86_sse4_1)
  f64 r;
  if constexpr ( Mode == 0 )
    __asm__("roundsd $0, %1, %0" : "=x"(r) : "x"(x));
  else if constexpr ( Mode == 1 )
    __asm__("roundsd $1, %1, %0" : "=x"(r) : "x"(x));
  else if constexpr ( Mode == 2 )
    __asm__("roundsd $2, %1, %0" : "=x"(r) : "x"(x));
  else
    __asm__("roundsd $3, %1, %0" : "=x"(r) : "x"(x));
  return r;
#elif defined(__micron_arch_arm64) && defined(__micron_arm_neon)
  if constexpr ( Mode == 0 )
    return simd::neon::get_lane_f64<0>(simd::neon::rint(simd::neon::splat_f64(x)));
  else if constexpr ( Mode == 1 )
    return simd::neon::get_lane_f64<0>(simd::neon::floor(simd::neon::splat_f64(x)));
  else if constexpr ( Mode == 2 )
    return simd::neon::get_lane_f64<0>(simd::neon::ceil(simd::neon::splat_f64(x)));
  else
    return simd::neon::get_lane_f64<0>(simd::neon::trunc(simd::neon::splat_f64(x)));
#elif defined(__micron_arch_arm32) && defined(__micron_arm_directed_rounding)
  f64 r;
  if constexpr ( Mode == 0 )
    __asm__("vrintn.f64 %P0, %P1" : "=w"(r) : "w"(x));
  else if constexpr ( Mode == 1 )
    __asm__("vrintm.f64 %P0, %P1" : "=w"(r) : "w"(x));
  else if constexpr ( Mode == 2 )
    __asm__("vrintp.f64 %P0, %P1" : "=w"(r) : "w"(x));
  else
    __asm__("vrintz.f64 %P0, %P1" : "=w"(r) : "w"(x));
  return r;
#else
  if constexpr ( Mode == 0 )
    return f64(__builtin_nearbyint(x));
  else if constexpr ( Mode == 1 )
    return f64(__builtin_floor(x));
  else if constexpr ( Mode == 2 )
    return f64(__builtin_ceil(x));
  else
    return f64(__builtin_trunc(x));
#endif
}

};      // namespace hw
};      // namespace math
};      // namespace micron
