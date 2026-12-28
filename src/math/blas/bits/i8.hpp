// Copyright (c) 2026 David Lucius Severus
// Distributed under the Boost Software License, Version 1.0.
#pragma once

#include "../../../bits/__arch.hpp"

#if !defined(__micron_simd_generic) && !defined(MICRON_NO_SIMD) && (defined(__micron_x86_avx2) || defined(__micron_arm_neon))
#include "../../../array/aggregate.hpp"
#include "../../../simd/aliases.hpp"

namespace micron::math::blas::mixed::__impl
{
// IMPORTANT: widen before centering since the signed difference can reach 255
struct __i8_dot {
#if defined(__micron_x86_avx2)
  static constexpr usize width = 16;
  __m256i sums{};

  template<bool Centered>
  static inline __m256i
  __load(const i8 *p, i32 zero) noexcept
  {
    auto x = simd::avx2::widen_i8_to_i16(simd::sse::loadu_i128(reinterpret_cast<const __m128i_u *>(p)));
    if constexpr ( Centered ) return simd::avx2::sub_i16(x, simd::avx::splat_i16(static_cast<i16>(zero)));
    return x;
  }

  inline void
  __add(__m256i x, __m256i y) noexcept
  {
    sums = simd::avx2::add_i32(sums, simd::avx2::madd_i16(x, y));
  }

  [[nodiscard]] inline i32
  __sum() const noexcept
  {
    const auto halves = simd::sse::add_i32(simd::avx2::extract_i128<0>(sums), simd::avx2::extract_i128<1>(sums));
    aggregate_array<i32, 4> lanes;
    simd::sse::storeu_i128(reinterpret_cast<__m128i_u *>(lanes.data()), halves);
    return (lanes[0] + lanes[1]) + (lanes[2] + lanes[3]);
  }
#else
  static constexpr usize width = 8;
  int32x4_t sums{};

  template<bool Centered>
  static inline int16x8_t
  __load(const i8 *p, i32 zero) noexcept
  {
    auto x = simd::neon::widen(simd::neon::load_i8_h(p));
    if constexpr ( Centered ) return simd::neon::sub(x, simd::neon::splat_i16(static_cast<i16>(zero)));
    return x;
  }

  inline void
  __add(int16x8_t x, int16x8_t y) noexcept
  {
    sums = simd::neon::mac_long(sums, simd::neon::low(x), simd::neon::low(y));
    sums = simd::neon::mac_long(sums, simd::neon::high(x), simd::neon::high(y));
  }

  [[nodiscard]] inline i32
  __sum() const noexcept
  {
#if defined(__micron_arch_arm64)
    return simd::neon::reduce_add(sums);
#else
    aggregate_array<i32, 4> lanes;
    simd::neon::store_i32(lanes.data(), sums);
    return (lanes[0] + lanes[1]) + (lanes[2] + lanes[3]);
#endif
  }
#endif
};

template<usize Columns, bool Centered, class Acc>
inline void
__i8_columns(usize k, const i8 *a, i32 za, const i8 *b, usize ldb, i32 zb, Acc *out) noexcept
{
  aggregate_array<__i8_dot, Columns> dots;
  usize z{};
  for ( ; z + __i8_dot::width <= k; z += __i8_dot::width ) {
    const auto x = __i8_dot::__load<Centered>(a + z, za);
    for ( usize j = 0; j < Columns; ++j ) dots[j].__add(x, __i8_dot::__load<Centered>(b + j * ldb + z, zb));
  }
  for ( usize j = 0; j < Columns; ++j ) {
    i32 sum = dots[j].__sum();
    for ( usize t = z; t < k; ++t ) sum += (static_cast<i32>(a[t]) - za) * (static_cast<i32>(b[j * ldb + t]) - zb);
    out[j] = sum;
  }
}

template<bool Centered, class Acc>
inline void
__i8_rows(usize m, usize n, usize k, const i8 *a, usize lda, i32 za, const i8 *b, usize ldb, i32 zb, Acc *out, usize ldc) noexcept
{
  for ( usize i = 0; i < m; ++i ) {
    usize j{};
    for ( ; j + 4 <= n; j += 4 ) __i8_columns<4, Centered>(k, a + i * lda, za, b + j * ldb, ldb, zb, out + i * ldc + j);
    for ( ; j < n; ++j ) __i8_columns<1, Centered>(k, a + i * lda, za, b + j * ldb, ldb, zb, out + i * ldc + j);
  }
}
};      // namespace micron::math::blas::mixed::__impl
#endif
