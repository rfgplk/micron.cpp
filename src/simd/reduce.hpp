//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// vectorised horizontal reductions over contiguous arrays

#include "simd.hpp"
#include "strings.hpp"
#include "types.hpp"

#include "../concepts.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

namespace micron
{
namespace simd
{

template<typename K>
concept reducible_key = (micron::is_integral_v<K> || micron::is_floating_point_v<K>)
                        && (sizeof(K) == 1 || sizeof(K) == 2 || sizeof(K) == 4 || sizeof(K) == 8);

template<bool Less, typename K>
[[gnu::always_inline]] inline usize
__arg_extreme_scalar(const K *p, usize n) noexcept
{
  usize bi = 0;
  K best = p[0];
  for ( usize i = 1; i < n; ++i ) {
    if constexpr ( Less ) {
      if ( p[i] < best ) {
        best = p[i];
        bi = i;
      }
    } else {
      if ( p[i] > best ) {
        best = p[i];
        bi = i;
      }
    }
  }
  return bi;
}

template<typename K>
consteval bool
__arg_extreme_has_simd() noexcept
{
#if defined(__micron_x86_avx2)
  return (micron::is_integral_v<K> && sizeof(K) == 4) || micron::is_same_v<K, float> || micron::is_same_v<K, double>;
#elif defined(__micron_arch_arm64) && defined(__micron_arm_neon)
  return (micron::is_integral_v<K> && sizeof(K) <= 4) || micron::is_same_v<K, float> || micron::is_same_v<K, double>;
#elif defined(__micron_arch_arm32) && defined(__micron_arm_neon)
  return (micron::is_integral_v<K> && sizeof(K) == 4) || micron::is_same_v<K, float>;
#else
  (void)0;
  return false;
#endif
}

template<bool Less, typename K>
[[gnu::always_inline]] inline K
__chunk_extreme(const K *p) noexcept
{
#if defined(__micron_x86_avx2)
  if constexpr ( micron::is_integral_v<K> && sizeof(K) == 4 ) {
    __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(p));
    __m128i lo = _mm256_castsi256_si128(v);
    __m128i hi = _mm256_extracti128_si256(v, 1);
    __m128i m;
    if constexpr ( micron::is_signed_v<K> ) {
      m = Less ? _mm_min_epi32(lo, hi) : _mm_max_epi32(lo, hi);
      m = Less ? _mm_min_epi32(m, _mm_shuffle_epi32(m, 0x4E)) : _mm_max_epi32(m, _mm_shuffle_epi32(m, 0x4E));
      m = Less ? _mm_min_epi32(m, _mm_shuffle_epi32(m, 0xB1)) : _mm_max_epi32(m, _mm_shuffle_epi32(m, 0xB1));
    } else {
      m = Less ? _mm_min_epu32(lo, hi) : _mm_max_epu32(lo, hi);
      m = Less ? _mm_min_epu32(m, _mm_shuffle_epi32(m, 0x4E)) : _mm_max_epu32(m, _mm_shuffle_epi32(m, 0x4E));
      m = Less ? _mm_min_epu32(m, _mm_shuffle_epi32(m, 0xB1)) : _mm_max_epu32(m, _mm_shuffle_epi32(m, 0xB1));
    }
    return static_cast<K>(_mm_cvtsi128_si32(m));
  } else if constexpr ( micron::is_same_v<K, float> ) {
    __m256 v = _mm256_loadu_ps(p);
    __m128 lo = _mm256_castps256_ps128(v);
    __m128 hi = _mm256_extractf128_ps(v, 1);
    __m128 m = Less ? _mm_min_ps(lo, hi) : _mm_max_ps(lo, hi);
    m = Less ? _mm_min_ps(m, _mm_movehl_ps(m, m)) : _mm_max_ps(m, _mm_movehl_ps(m, m));
    m = Less ? _mm_min_ps(m, _mm_shuffle_ps(m, m, 0x55)) : _mm_max_ps(m, _mm_shuffle_ps(m, m, 0x55));
    return _mm_cvtss_f32(m);
  } else {      // double
    __m256d v = _mm256_loadu_pd(p);
    __m128d lo = _mm256_castpd256_pd128(v);
    __m128d hi = _mm256_extractf128_pd(v, 1);
    __m128d m = Less ? _mm_min_pd(lo, hi) : _mm_max_pd(lo, hi);
    m = Less ? _mm_min_pd(m, _mm_unpackhi_pd(m, m)) : _mm_max_pd(m, _mm_unpackhi_pd(m, m));
    return _mm_cvtsd_f64(m);
  }
#elif defined(__micron_arch_arm64) && defined(__micron_arm_neon)
  if constexpr ( micron::is_integral_v<K> && sizeof(K) == 1 ) {
    if constexpr ( micron::is_signed_v<K> ) {
      int8x16_t v = vld1q_s8(reinterpret_cast<const signed char *>(p));
      return static_cast<K>(Less ? vminvq_s8(v) : vmaxvq_s8(v));
    } else {
      uint8x16_t v = vld1q_u8(reinterpret_cast<const unsigned char *>(p));
      return static_cast<K>(Less ? vminvq_u8(v) : vmaxvq_u8(v));
    }
  } else if constexpr ( micron::is_integral_v<K> && sizeof(K) == 2 ) {
    if constexpr ( micron::is_signed_v<K> ) {
      int16x8_t v = vld1q_s16(reinterpret_cast<const signed short *>(p));
      return static_cast<K>(Less ? vminvq_s16(v) : vmaxvq_s16(v));
    } else {
      uint16x8_t v = vld1q_u16(reinterpret_cast<const unsigned short *>(p));
      return static_cast<K>(Less ? vminvq_u16(v) : vmaxvq_u16(v));
    }
  } else if constexpr ( micron::is_integral_v<K> && sizeof(K) == 4 ) {
    if constexpr ( micron::is_signed_v<K> ) {
      int32x4_t v = vld1q_s32(reinterpret_cast<const signed int *>(p));
      return static_cast<K>(Less ? vminvq_s32(v) : vmaxvq_s32(v));
    } else {
      uint32x4_t v = vld1q_u32(reinterpret_cast<const unsigned int *>(p));
      return static_cast<K>(Less ? vminvq_u32(v) : vmaxvq_u32(v));
    }
  } else if constexpr ( micron::is_same_v<K, float> ) {
    float32x4_t v = vld1q_f32(p);
    return Less ? vminvq_f32(v) : vmaxvq_f32(v);
  } else {      // double : 2-lane fold (no vminvq_f64)
    float64x2_t v = vld1q_f64(p);
    double a = vgetq_lane_f64(v, 0), b = vgetq_lane_f64(v, 1);
    return Less ? (a < b ? a : b) : (a > b ? a : b);
  }
#elif defined(__micron_arch_arm32) && defined(__micron_arm_neon)
  if constexpr ( micron::is_integral_v<K> && sizeof(K) == 4 ) {
    if constexpr ( micron::is_signed_v<K> ) {
      int32x4_t v = vld1q_s32(reinterpret_cast<const signed int *>(p));
      int32x2_t r = Less ? vpmin_s32(vget_low_s32(v), vget_high_s32(v)) : vpmax_s32(vget_low_s32(v), vget_high_s32(v));
      r = Less ? vpmin_s32(r, r) : vpmax_s32(r, r);
      return static_cast<K>(vget_lane_s32(r, 0));
    } else {
      uint32x4_t v = vld1q_u32(reinterpret_cast<const unsigned int *>(p));
      uint32x2_t r = Less ? vpmin_u32(vget_low_u32(v), vget_high_u32(v)) : vpmax_u32(vget_low_u32(v), vget_high_u32(v));
      r = Less ? vpmin_u32(r, r) : vpmax_u32(r, r);
      return static_cast<K>(vget_lane_u32(r, 0));
    }
  } else {      // float
    float32x4_t v = vld1q_f32(p);
    float32x2_t r = Less ? vpmin_f32(vget_low_f32(v), vget_high_f32(v)) : vpmax_f32(vget_low_f32(v), vget_high_f32(v));
    r = Less ? vpmin_f32(r, r) : vpmax_f32(r, r);
    return vget_lane_f32(r, 0);
  }
#else
  return p[0];
#endif
}

template<typename K>
consteval usize
__chunk_lanes() noexcept
{
#if defined(__micron_x86_avx2)
  return 32 / sizeof(K);
#elif (defined(__micron_arch_arm64) || defined(__micron_arch_arm32)) && defined(__micron_arm_neon)
  return 16 / sizeof(K);
#else
  return 1;
#endif
}

// Keep independent lane minima/maxima in registers. A single horizontal
// reduction followed by the first matching lane preserves ties across blocks.
template<bool Less, typename K>
inline usize
arg_extreme(const K *p, usize n) noexcept
{
  if ( n <= 1 ) return 0;
#if defined(__micron_scan_lanes)
  if constexpr ( __lane_ok<K> && !micron::is_same_v<K, bool> && !micron::is_enum_v<K> ) {
    constexpr usize width = __lane_elems<K>;
    if ( n >= 4 * width ) {
      typedef K V __attribute__((vector_size(sizeof(K) * width)));
      auto combine = [](V a, V b) {
        if constexpr ( Less )
          return (b < a) ? b : a;
        else
          return (b > a) ? b : a;
      };
      auto load = [&](usize i) {
        V v;
        __builtin_memcpy(&v, p + i, sizeof(V));
        return v;
      };
      V a{}, b{}, c{}, d{};
      if constexpr ( micron::is_floating_point_v<K> ) {
        // The scalar scan retains an initial NaN and ignores all later NaNs.
        if ( __builtin_isnan(p[0]) ) return 0;
        for ( usize j = 0; j < width; ++j ) a[j] = p[0];
        b = c = d = a;
      } else {
        a = load(0);
        b = load(width);
        c = load(2 * width);
        d = load(3 * width);
      }
      usize i = micron::is_floating_point_v<K> ? 0 : 4 * width;
      for ( ; n - i >= 4 * width; i += 4 * width ) {
        a = combine(a, load(i));
        b = combine(b, load(i + width));
        c = combine(c, load(i + 2 * width));
        d = combine(d, load(i + 3 * width));
      }
      a = combine(combine(a, b), combine(c, d));
      for ( ; n - i >= width; i += width ) a = combine(a, load(i));
      K best = a[0];
      for ( usize j = 1; j < width; ++j )
        if ( Less ? a[j] < best : a[j] > best ) best = a[j];
      for ( ; i < n; ++i )
        if ( Less ? p[i] < best : p[i] > best ) best = p[i];
      return find_first_elem(p, n, best);
    }
  }
#endif
  return __arg_extreme_scalar<Less, K>(p, n);
}

// convenience wrappers
template<typename K>
[[gnu::always_inline]] inline usize
argmin(const K *p, usize n) noexcept
{
  return arg_extreme<true, K>(p, n);
}

template<typename K>
[[gnu::always_inline]] inline usize
argmax(const K *p, usize n) noexcept
{
  return arg_extreme<false, K>(p, n);
}

// quake specific code
// TODO: move out

inline usize
first_quake_violation(const u32 *nc, usize H, u32 an, u32 ad) noexcept
{
  if ( H < 2 || !ad ) return H;
  const usize lim = H - 1;      // i ranges over [0, lim)
  usize i = 0;

#if defined(__micron_x86_avx2) || defined(__micron_arm_neon)
  if ( static_cast<u64>(ad) * nc[1] > static_cast<u64>(an) * nc[0] ) return 0;
  // For an/ad >= 1, every non-increasing pair is safe. For ratios >= 1/2
  // the same holds when the next count is at most half the current count.
  // Recheck the first uncertain block with exact products.
  auto skip = [&]<unsigned Shift>() {
#if defined(__micron_x86_avx2)
    constexpr usize width = 8;
    auto valid = [&](usize j) {
      auto a = _mm256_loadu_si256(reinterpret_cast<const i256 *>(nc + j));
      const auto b = _mm256_loadu_si256(reinterpret_cast<const i256 *>(nc + j + 1));
      if constexpr ( Shift ) a = _mm256_srli_epi32(a, Shift);
      return _mm256_cmpeq_epi32(_mm256_max_epu32(a, b), a);
    };
    auto all = [](i256 m) { return _mm256_movemask_epi8(m) == -1; };
#else
    constexpr usize width = 4;
    auto valid = [&](usize j) {
      auto a = vld1q_u32(nc + j);
      if constexpr ( Shift ) a = vshrq_n_u32(a, 1);
      return vcgeq_u32(a, vld1q_u32(nc + j + 1));
    };
    auto all = [](uint32x4_t m) { return __builtin_bit_cast(u64, vget_low_u32(m) & vget_high_u32(m)) == ~u64(0); };
#endif
    for ( ; lim - i >= 2 * width; i += 2 * width ) {
      if ( !all(valid(i) & valid(i + width)) ) return;
    }
    if ( lim - i >= width ) {
      if ( !all(valid(i)) ) return;
      i += width;
    }
    if ( i && i < lim && all(valid(lim - width)) ) i = lim;
  };
  if ( an >= ad )
    skip.template operator()<0>();
  else if ( an >= ad - an )
    skip.template operator()<1>();
  if ( i == lim ) return H;
#endif

#if defined(__micron_x86_avx2)
  const __m256i van = _mm256_set1_epi32(static_cast<int>(an));
  const __m256i vad = _mm256_set1_epi32(static_cast<int>(ad));
  if ( lim - i >= 32 ) {
    // Common heap counts fit signed dwords. Leave the loop at the first
    // uncertain block and recheck from there with full unsigned products.
    const u32 factor = an > ad ? an : ad;
    const auto limit = _mm256_set1_epi32(static_cast<int>(0x7fffffffu / factor));
    for ( ; lim - i >= 8; i += 8 ) {
      const auto a = _mm256_loadu_si256(reinterpret_cast<const i256 *>(nc + i));
      const auto b = _mm256_loadu_si256(reinterpret_cast<const i256 *>(nc + i + 1));
      const auto max_count = _mm256_max_epu32(a, b);
      const auto wide = max_count | _mm256_cmpgt_epi32(max_count, limit);
      const auto gt = _mm256_cmpgt_epi32(_mm256_mullo_epi32(b, vad), _mm256_mullo_epi32(a, van));
      if ( _mm256_movemask_ps(_mm256_castsi256_ps(wide | gt)) ) break;
    }
  }
  // A 31-bit multiplier guarantees that the full product fits a signed 64-bit lane.
  const __m256i sign = (an | ad) >> 31 ? _mm256_set1_epi64x(-0x7fffffffffffffffLL - 1) : _mm256_setzero_si256();
  auto violations = [&](i256 a, i256 b) {
    const auto lhs = _mm256_xor_si256(_mm256_mul_epu32(b, vad), sign);
    const auto rhs = _mm256_xor_si256(_mm256_mul_epu32(a, van), sign);
    return static_cast<unsigned>(_mm256_movemask_pd(_mm256_castsi256_pd(_mm256_cmpgt_epi64(lhs, rhs))));
  };
  for ( ; lim - i >= 8; i += 8 ) {
    const auto a = _mm256_loadu_si256(reinterpret_cast<const i256 *>(nc + i));
    const auto b = _mm256_loadu_si256(reinterpret_cast<const i256 *>(nc + i + 1));
    // The final odd pair needs nc[i+8]. Reuse b's high dwords to avoid an overread.
    const unsigned even = violations(a, b);
    const unsigned odd = violations(b, _mm256_srli_epi64(b, 32));
    if ( even | odd ) {
      const auto e = 2 * __builtin_ctz(even | 16u);
      const auto o = 2 * __builtin_ctz(odd | 16u) + 1;
      return i + static_cast<usize>(e < o ? e : o);
    }
  }
#elif defined(__micron_arm_neon)
  const auto van = vdup_n_u32(an), vad = vdup_n_u32(ad);
  for ( ; lim - i >= 4; i += 4 ) {
    const auto a = vld1q_u32(nc + i), b = vld1q_u32(nc + i + 1);
    const auto lo = vmull_u32(vget_low_u32(b), vad) > vmull_u32(vget_low_u32(a), van);
    const auto hi = vmull_u32(vget_high_u32(b), vad) > vmull_u32(vget_high_u32(a), van);
    if ( lo[0] ) return i;
    if ( lo[1] ) return i + 1;
    if ( hi[0] ) return i + 2;
    if ( hi[1] ) return i + 3;
  }
#endif

  for ( ; i < lim; ++i )
    if ( static_cast<u64>(ad) * nc[i + 1] > static_cast<u64>(an) * nc[i] ) return i;
  return H;
}

};      // namespace simd
};      // namespace micron
