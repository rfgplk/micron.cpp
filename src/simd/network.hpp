//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// SIMD sorting-network primitives: lane-wise compare-exchange of two contiguous
// blocks (block min/max), and a vectorised Batcher bitonic sort over a power-of-
// two array

#include "simd.hpp"
#include "types.hpp"

#include "../concepts.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

namespace micron
{
namespace simd
{

template<typename K>
consteval bool
__net_has_simd() noexcept
{
  if constexpr ( micron::is_same_v<K, bool> ) return false;
#if defined(__micron_x86_avx2)
  return (micron::is_integral_v<K> && sizeof(K) <= 4) || micron::is_same_v<K, float> || micron::is_same_v<K, double>;
#elif defined(__micron_arch_arm64) && defined(__micron_arm_neon)
  return (micron::is_integral_v<K> && sizeof(K) <= 4) || micron::is_same_v<K, float> || micron::is_same_v<K, double>;
#elif defined(__micron_arch_arm32) && defined(__micron_arm_neon)
  return (micron::is_integral_v<K> && sizeof(K) <= 4) || micron::is_same_v<K, float>;      // no f64 vector min on arm32
#else
  (void)0;
  return false;
#endif
}

// SIMD lanes per block for T (full register width / element size)
template<typename K>
consteval usize
__net_lanes() noexcept
{
#if defined(__micron_x86_avx2)
  return 32 / sizeof(K);
#elif (defined(__micron_arch_arm64) || defined(__micron_arch_arm32)) && defined(__micron_arm_neon)
  return 16 / sizeof(K);
#else
  return 1;
#endif
}

template<typename T>
[[gnu::always_inline]] inline void
__block_cmpswap(T *lo, T *hi, bool asc) noexcept
{
#if defined(__micron_x86_avx2)
  if constexpr ( micron::is_floating_point_v<T> ) {
    // MIN/MAX can both choose the second operand on equality or NaN.
    // A single compare and two complementary selects retain both inputs.
    typedef T V __attribute__((vector_size(32)));
    V a, b;
    __builtin_memcpy(&a, lo, sizeof(V));
    __builtin_memcpy(&b, hi, sizeof(V));
    const auto swap = asc ? (b < a) : (a < b);
    const V l = swap ? b : a, h = swap ? a : b;
    __builtin_memcpy(lo, &l, sizeof(V));
    __builtin_memcpy(hi, &h, sizeof(V));
  } else {
    __m256i A = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(lo));
    __m256i B = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(hi));
    __m256i mn, mx;
    if constexpr ( sizeof(T) == 1 ) {
      mn = micron::is_signed_v<T> ? _mm256_min_epi8(A, B) : _mm256_min_epu8(A, B);
      mx = micron::is_signed_v<T> ? _mm256_max_epi8(A, B) : _mm256_max_epu8(A, B);
    } else if constexpr ( sizeof(T) == 2 ) {
      mn = micron::is_signed_v<T> ? _mm256_min_epi16(A, B) : _mm256_min_epu16(A, B);
      mx = micron::is_signed_v<T> ? _mm256_max_epi16(A, B) : _mm256_max_epu16(A, B);
    } else {
      mn = micron::is_signed_v<T> ? _mm256_min_epi32(A, B) : _mm256_min_epu32(A, B);
      mx = micron::is_signed_v<T> ? _mm256_max_epi32(A, B) : _mm256_max_epu32(A, B);
    }
    _mm256_storeu_si256(reinterpret_cast<__m256i *>(lo), asc ? mn : mx);
    _mm256_storeu_si256(reinterpret_cast<__m256i *>(hi), asc ? mx : mn);
  }
#elif (defined(__micron_arch_arm64) || defined(__micron_arch_arm32)) && defined(__micron_arm_neon)
  if constexpr ( micron::is_floating_point_v<T> ) {
    typedef T V __attribute__((vector_size(16)));
    V a, b;
    __builtin_memcpy(&a, lo, sizeof(V));
    __builtin_memcpy(&b, hi, sizeof(V));
    const auto swap = asc ? (b < a) : (a < b);
    const V l = swap ? b : a, h = swap ? a : b;
    __builtin_memcpy(lo, &l, sizeof(V));
    __builtin_memcpy(hi, &h, sizeof(V));
  } else if constexpr ( sizeof(T) == 1 ) {
    if constexpr ( micron::is_signed_v<T> ) {
      int8x16_t A = vld1q_s8(reinterpret_cast<const signed char *>(lo)), B = vld1q_s8(reinterpret_cast<const signed char *>(hi));
      int8x16_t mn = vminq_s8(A, B), mx = vmaxq_s8(A, B);
      vst1q_s8(reinterpret_cast<signed char *>(lo), asc ? mn : mx);
      vst1q_s8(reinterpret_cast<signed char *>(hi), asc ? mx : mn);
    } else {
      uint8x16_t A = vld1q_u8(reinterpret_cast<const unsigned char *>(lo)), B = vld1q_u8(reinterpret_cast<const unsigned char *>(hi));
      uint8x16_t mn = vminq_u8(A, B), mx = vmaxq_u8(A, B);
      vst1q_u8(reinterpret_cast<unsigned char *>(lo), asc ? mn : mx);
      vst1q_u8(reinterpret_cast<unsigned char *>(hi), asc ? mx : mn);
    }
  } else if constexpr ( sizeof(T) == 2 ) {
    if constexpr ( micron::is_signed_v<T> ) {
      int16x8_t A = vld1q_s16(reinterpret_cast<const signed short *>(lo)), B = vld1q_s16(reinterpret_cast<const signed short *>(hi));
      int16x8_t mn = vminq_s16(A, B), mx = vmaxq_s16(A, B);
      vst1q_s16(reinterpret_cast<signed short *>(lo), asc ? mn : mx);
      vst1q_s16(reinterpret_cast<signed short *>(hi), asc ? mx : mn);
    } else {
      uint16x8_t A = vld1q_u16(reinterpret_cast<const unsigned short *>(lo)), B = vld1q_u16(reinterpret_cast<const unsigned short *>(hi));
      uint16x8_t mn = vminq_u16(A, B), mx = vmaxq_u16(A, B);
      vst1q_u16(reinterpret_cast<unsigned short *>(lo), asc ? mn : mx);
      vst1q_u16(reinterpret_cast<unsigned short *>(hi), asc ? mx : mn);
    }
  } else {      // 4-byte integer
    if constexpr ( micron::is_signed_v<T> ) {
      int32x4_t A = vld1q_s32(reinterpret_cast<const signed int *>(lo)), B = vld1q_s32(reinterpret_cast<const signed int *>(hi));
      int32x4_t mn = vminq_s32(A, B), mx = vmaxq_s32(A, B);
      vst1q_s32(reinterpret_cast<signed int *>(lo), asc ? mn : mx);
      vst1q_s32(reinterpret_cast<signed int *>(hi), asc ? mx : mn);
    } else {
      uint32x4_t A = vld1q_u32(reinterpret_cast<const unsigned int *>(lo)), B = vld1q_u32(reinterpret_cast<const unsigned int *>(hi));
      uint32x4_t mn = vminq_u32(A, B), mx = vmaxq_u32(A, B);
      vst1q_u32(reinterpret_cast<unsigned int *>(lo), asc ? mn : mx);
      vst1q_u32(reinterpret_cast<unsigned int *>(hi), asc ? mx : mn);
    }
  }
#else
  // scalar fallback (also used when __net_has_simd is false): element-wise
  constexpr usize L = __net_lanes<T>() > 1 ? __net_lanes<T>() : 1;
  for ( usize i = 0; i < L; ++i ) {
    T x = lo[i], y = hi[i];
    T mn = x < y ? x : y, mx = x < y ? y : x;
    lo[i] = asc ? mn : mx;
    hi[i] = asc ? mx : mn;
  }
#endif
}

template<typename T>
[[gnu::always_inline]] inline void
__scalar_stage(T *a, usize n, usize j, usize k) noexcept
{
  // Every 2*j run contains j disjoint pairs, all in the same direction.
  for ( usize base = 0; base < n; base += 2 * j ) {
    const bool asc = (base & k) == 0;
    for ( usize i = base; i < base + j; ++i ) {
      const T x = a[i], y = a[i + j];
      const bool swap = asc ? y < x : x < y;
      a[i] = swap ? y : x;
      a[i + j] = swap ? x : y;
    }
  }
}

// Once partners fit within a register, the remaining compare-exchanges
// need no intermediate stores. Lane i compares with i xor J.
template<usize J, bool Asc, typename V, usize... I>
[[gnu::always_inline]] inline V
__merge_lanes(V x, micron::index_sequence<I...> lanes) noexcept
{
  const V other = __builtin_shufflevector(x, x, (I ^ J)...);
  using M = decltype(x < other);
  const M low{ -static_cast<int>(((I & J) == 0) == Asc)... };
  const V minimum = (other < x) ? other : x;
  const V maximum = (other > x) ? other : x;
  const V merged = low ? minimum : maximum;
  if constexpr ( J > 1 )
    return __merge_lanes<J / 2, Asc>(merged, lanes);
  else
    return merged;
}

template<typename T, usize W>
[[gnu::always_inline]] inline void
__finish_merge(T *a, usize n, usize k) noexcept
{
  typedef T V __attribute__((vector_size(sizeof(T) * W)));
  constexpr auto lanes = micron::make_index_sequence<W>{};
  for ( usize i = 0; i < n; i += W ) {
    V v;
    __builtin_memcpy(&v, a + i, sizeof(V));
    v = (i & k) ? __merge_lanes<W / 2, false>(v, lanes) : __merge_lanes<W / 2, true>(v, lanes);
    __builtin_memcpy(a + i, &v, sizeof(V));
  }
}

template<typename T>
inline void
bitonic_sort_pow2(T *a, usize n) noexcept
{
  if ( n < 2 ) return;
  if constexpr ( __net_has_simd<T>() ) {
    constexpr usize W = __net_lanes<T>();
    for ( usize k = 2; k && k <= n; k <<= 1 ) {
      for ( usize j = k >> 1; j > 0; j >>= 1 ) {
        if ( j >= W ) {
          for ( usize base = 0; base < n; base += 2 * j )
            for ( usize i = base; i < base + j; i += W ) __block_cmpswap<T>(a + i, a + i + j, (base & k) == 0);
        } else if ( j == W / 2 ) {
          __finish_merge<T, W>(a, n, k);
          break;
        } else {
          __scalar_stage<T>(a, n, j, k);
        }
      }
    }
  } else {
    for ( usize k = 2; k && k <= n; k <<= 1 )
      for ( usize j = k >> 1; j > 0; j >>= 1 ) __scalar_stage<T>(a, n, j, k);
  }
}

};      // namespace simd
};      // namespace micron
