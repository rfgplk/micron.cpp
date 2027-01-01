//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"
#include "../simd/aliases.hpp"
#include "../simd/intrin.hpp"
#include "../simd/types.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

#include "bits/root.hpp"
#include "bits/sqrt.hpp"

#include "generic.hpp"

#include "__asm/hw.hpp"

#if defined(__micron_arch_wasm_any)
#include "../bits/wasm/simd/math.hpp"
#endif

namespace micron
{
namespace math
{

using mkbits::sqrt_ns::nth_root;

constexpr f32
cbrt(const f32 x)
{
  return mkbits::sqrt_ns::cbrt(x);
}

constexpr f64
cbrtd(const f64 x)
{
  return mkbits::sqrt_ns::cbrt(x);
}

constexpr flong
cbrtdl(const flong x)
{
  return mkbits::sqrt_ns::cbrt(x);
}

constexpr float
fsqrt(float x) noexcept
{
  return float(mkbits::sqrt_ns::sqrt<f32>(f32(x)));
}

constexpr double
fsqrt(double x) noexcept
{
  return double(mkbits::sqrt_ns::sqrt<f64>(f64(x)));
}

#if !defined(__micron_no_long_double)
constexpr long double
fsqrt(long double x) noexcept
{
#if defined(__micron_arch_wasm_any)
  return mkbits::sqrt_ns::sqrt<flong>(x);
#else
  return static_cast<long double>(mkbits::sqrt_ns::sqrt<f64>(f64(x)));
#endif
}
#endif

constexpr float
frsqrt(float x) noexcept
{
  return float(mkbits::sqrt_ns::rsqrt<f32>(f32(x)));
}

constexpr double
frsqrt(double x) noexcept
{
  return double(mkbits::sqrt_ns::rsqrt<f64>(f64(x)));
}

#if !defined(__micron_no_long_double)
constexpr long double
frsqrt(long double x) noexcept
{
#if defined(__micron_arch_wasm_any)
  return mkbits::sqrt_ns::rsqrt<flong>(x);
#else
  return static_cast<long double>(mkbits::sqrt_ns::rsqrt<f64>(f64(x)));
#endif
}
#endif

constexpr u32
fsqrt(u32 x) noexcept
{
  return static_cast<u32>(hw::sqrt_sd(f64(x)));
}

constexpr u64
fsqrt(u64 x) noexcept
{
  // an upper estimate avoids an unsigned integer conversion and overshoots by at most one before rounding
  const auto estimate = hw::__madd_sd(f64(i64(x >> 1)), 2.0, 1.0);
  // round to the nearest candidate so excess precision cannot truncate a square just below its exact root
  const u64 r = u64(i64(hw::sqrt_sd(estimate) + 0.5));
  // NOTE: the residual fits in 34 signed bits even when the square wraps at two to the sixty fourth
  return r - ((x - r * r) >> 63);
}

constexpr i32
fsqrt(i32 x) noexcept
{
  return x < 0 ? 0 : static_cast<i32>(hw::sqrt_sd(f64(x)));
}

constexpr i64
fsqrt(i64 x) noexcept
{
  if ( x < 0 ) return 0;
  const u64 r = u64(i64(hw::sqrt_sd(f64(x)) + 0.5));
  return i64(r - u64(r * r > u64(x)));
}

template<typename T>
  requires micron::is_arithmetic_v<T>
constexpr T
sqrt(T x) noexcept
{
  return fsqrt(x);
}

inline float
gsqrt(const float x)
{
  return fsqrt(x);
}

inline float
fsqrt_simd(const float x)
{
  return fsqrt(x);
}

inline float
ss_sqrt(const float x)
{
  return fsqrt(x);
}

// exact 1/sqrt(x) on every arch
inline float
ss_rsqrt(const float x)
{
  return 1.0f / fsqrt(x);
}

inline double
sd_sqrt(const double x)
{
  return fsqrt(x);
}

inline double
sd_rsqrt(const double x)
{
  return 1.0 / fsqrt(x);
}

#if defined(__micron_fast_math) && !defined(__micron_arch_wasm_any)
// recover the integer significand before a denormal operand is flushed to zero
template<typename F, typename V>
[[gnu::cold, gnu::noinline]] inline V
__vsqrt_small(V x) noexcept
{
  struct packet {
    F values[sizeof(V) / sizeof(F)];
  };
  auto lanes = __builtin_bit_cast(packet, x);
  for ( auto &v : lanes.values ) v = mkbits::sqrt_ns::sqrt(v);
  return __builtin_bit_cast(V, lanes);
}
#endif

#if defined(__micron_arch_wasm_any)
template<simd::__wasm_real_packet V>
[[gnu::always_inline]] inline V
vsqrt(V v) noexcept
{
  return simd::sqrt(v);
}

template<simd::__wasm_real_packet V>
[[gnu::always_inline]] inline V
vrsqrt_approx(V v) noexcept
{
  return simd::rsqrt14(v);
}
#elif defined(__micron_x86_sse2) && !defined(__micron_simd_generic)
__attribute__((always_inline)) inline simd::f128
vsqrt(simd::f128 v) noexcept
{
#if defined(__micron_fast_math)
  if ( simd::sse::movemask_f32(simd::sse::lt_f32(v, simd::sse::splat_f32(0x1p-126f))) ) [[unlikely]]
    return __vsqrt_small<float>(v);
#endif
#if defined(__micron_compiler_clang) && defined(__micron_fast_math)
  return hw::__sqrt_exact(v);
#else
  return simd::sse::sqrt_f32(v);
#endif
}

__attribute__((always_inline)) inline simd::d128
vsqrt(simd::d128 v) noexcept
{
#if defined(__micron_fast_math)
  if ( simd::sse::movemask_f64(simd::sse::lt_f64(v, simd::sse::splat_f64(0x1p-1022))) ) [[unlikely]]
    return __vsqrt_small<double>(v);
#endif
  return simd::sse::sqrt_f64(v);
}

__attribute__((always_inline)) inline simd::f128
vrsqrt_approx(simd::f128 v) noexcept
{
  return simd::sse::rsqrt_f32(v);
}
#elif defined(__micron_arch_arm_any) && defined(__micron_arm_neon)
__attribute__((always_inline)) inline simd::f128
vsqrt(simd::f128 v) noexcept
{
#if defined(__micron_arch_arm64)
#if defined(__micron_fast_math)
  if ( simd::neon::reduce_max(simd::neon::lt(v, simd::neon::splat_f32(0x1p-126f))) ) [[unlikely]]
    return __vsqrt_small<float>(v);
#endif
  return simd::neon::sqrt(v);
#else
  float tmp[4];
  simd::neon::store_f32(tmp, v);
  for ( auto &x : tmp ) x = fsqrt(x);
  return simd::neon::load_f32(tmp);
#endif
}

#if defined(__micron_arch_arm64)
__attribute__((always_inline)) inline simd::d128
vsqrt(simd::d128 v) noexcept
{
#if defined(__micron_fast_math)
  const auto small = simd::neon::lt(v, simd::neon::splat_f64(0x1p-1022));
  if ( small[0] | small[1] ) [[unlikely]]
    return __vsqrt_small<double>(v);
#endif
  return simd::neon::sqrt(v);
}
#endif

__attribute__((always_inline)) inline simd::f128
vrsqrt_approx(simd::f128 v) noexcept
{
  return simd::neon::rsqrt_est(v);
}
#endif

#if defined(__micron_x86_avx) && !defined(__micron_simd_generic)
__attribute__((always_inline)) inline simd::f256
vsqrt(simd::f256 v) noexcept
{
#if defined(__micron_fast_math)
  if ( simd::avx::movemask_f32(simd::avx::cmp_f32<_CMP_LT_OQ>(v, simd::avx::splat_f32(0x1p-126f))) ) [[unlikely]]
    return __vsqrt_small<float>(v);
#endif
#if defined(__micron_compiler_clang) && defined(__micron_fast_math)
  return hw::__sqrt_exact(v);
#else
  return simd::avx::sqrt_f32(v);
#endif
}

__attribute__((always_inline)) inline simd::d256
vsqrt(simd::d256 v) noexcept
{
#if defined(__micron_fast_math)
  if ( simd::avx::movemask_f64(simd::avx::cmp_f64<_CMP_LT_OQ>(v, simd::avx::splat_f64(0x1p-1022))) ) [[unlikely]]
    return __vsqrt_small<double>(v);
#endif
  return simd::avx::sqrt_f64(v);
}

__attribute__((always_inline)) inline simd::f256
vrsqrt_approx(simd::f256 v) noexcept
{
  return simd::avx::rsqrt_f32(v);
}
#endif

#if defined(__micron_x86_avx512f) && !defined(__micron_simd_generic)
__attribute__((always_inline)) inline simd::f512
vsqrt(simd::f512 v) noexcept
{
#if defined(__micron_fast_math)
  if ( simd::avx512::cmp_mask_f32(v, simd::avx512::splat_f32(0x1p-126f), _CMP_LT_OQ) ) [[unlikely]]
    return __vsqrt_small<float>(v);
#endif
#if defined(__micron_compiler_clang) && defined(__micron_fast_math)
  return hw::__sqrt_exact(v);
#else
  return simd::avx512::sqrt_f32(v);
#endif
}

__attribute__((always_inline)) inline simd::d512
vsqrt(simd::d512 v) noexcept
{
#if defined(__micron_fast_math)
  if ( simd::avx512::cmp_mask_f64(v, simd::avx512::splat_f64(0x1p-1022), _CMP_LT_OQ) ) [[unlikely]]
    return __vsqrt_small<double>(v);
#endif
  return simd::avx512::sqrt_f64(v);
}

__attribute__((always_inline)) inline simd::f512
vrsqrt_approx(simd::f512 v) noexcept
{
  return simd::avx512::rsqrt14_f32(v);
}
#endif

};      // namespace math
};      // namespace micron
