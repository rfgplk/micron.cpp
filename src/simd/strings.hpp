//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "simd.hpp"
#include "types.hpp"

#include "bitwise.hpp"

namespace micron
{
namespace simd
{

inline usize
sse_strlen(const char *str)
{
  const char *p = str;
#if defined(__micron_x86_sse2) || defined(__micron_arm_neon)
  // A mapped page can contain several objects. Only load packets within this string's storage.
  usize remaining = __builtin_dynamic_object_size(str, 1);
  if ( remaining == static_cast<usize>(-1) ) {
    while ( *p ) ++p;
    return static_cast<usize>(p - str);
  }
#if defined(__micron_x86_avx2)
  constexpr usize width = 32;
#else
  constexpr usize width = 16;
#endif
  // An aligned block cannot cross a page into an inaccessible mapping.
  while ( remaining && (reinterpret_cast<uintptr_t>(p) & (width - 1)) ) {
    if ( *p == '\0' ) return static_cast<usize>(p - str);
    ++p;
    --remaining;
  }
  for ( ; remaining >= width; p += width, remaining -= width ) {
#if defined(__micron_x86_avx2)
    const auto v = _mm256_load_si256(reinterpret_cast<const i256 *>(p));
    const auto mask = _mm256_movemask_epi8(_mm256_cmpeq_epi8(v, _mm256_setzero_si256()));
#elif defined(__micron_x86_sse2)
    const auto v = _mm_load_si128(reinterpret_cast<const i128 *>(p));
    const auto mask = _mm_movemask_epi8(_mm_cmpeq_epi8(v, _mm_setzero_si128()));
#else
    const auto v = vld1q_u8(reinterpret_cast<const u8 *>(p));
    const auto mask = __neon_movemask_u8(vceqq_u8(v, vdupq_n_u8(0)));
#endif
    if ( mask ) return static_cast<usize>((p - str) + __builtin_ctz(static_cast<unsigned>(mask)));
  }
  while ( remaining && *p ) {
    ++p;
    --remaining;
  }
#else
  while ( *p ) ++p;
#endif
  return static_cast<usize>(p - str);
}

template<typename T>
[[gnu::always_inline]] static inline usize
__simd_find_byte(const T *p, usize len, T ch) noexcept
{
  if ( len == 0 ) return len;
#if defined(__micron_x86_avx2)
  return micron::simd::find_first_set_256(p, len, static_cast<char>(ch));
#else
  return micron::simd::find_first_set_128(p, len, static_cast<char>(ch));
#endif
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// element scans

template<typename T>
[[gnu::always_inline]] static inline auto
__elem_bits(T ch) noexcept
{
  if constexpr ( sizeof(T) == 1 )
    return __builtin_bit_cast(u8, ch);
  else if constexpr ( sizeof(T) == 2 )
    return __builtin_bit_cast(u16, ch);
  else if constexpr ( sizeof(T) == 4 )
    return __builtin_bit_cast(u32, ch);
  else
    return __builtin_bit_cast(u64, ch);
}

template<typename T>
concept __scan_width = (micron::is_integral_v<T> || micron::is_enum_v<T> || micron::is_same_v<T, float> || micron::is_same_v<T, double>)
                       && (sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 || sizeof(T) == 8);

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// lane primitives

#if defined(__micron_x86_avx2)
#define __micron_scan_lanes 1

template<typename T> inline constexpr usize __lane_elems = 32 / sizeof(T);

using __lane_bits_t = unsigned;

template<typename T>
[[gnu::always_inline]] static inline __m256i
__lane_load(const T *q) noexcept
{
  return _mm256_loadu_si256(reinterpret_cast<const __m256i *>(q));
}

template<typename T>
[[gnu::always_inline]] static inline __m256i
__lane_bcast(T ch) noexcept
{
  const auto nb = __elem_bits(ch);
  if constexpr ( sizeof(T) == 1 )
    return _mm256_set1_epi8(static_cast<char>(nb));
  else if constexpr ( sizeof(T) == 2 )
    return _mm256_set1_epi16(static_cast<short>(nb));
  else if constexpr ( sizeof(T) == 4 )
    return _mm256_set1_epi32(static_cast<int>(nb));
  else
    return _mm256_set1_epi64x(static_cast<long long>(nb));
}

template<typename T>
[[gnu::always_inline]] static inline __m256i
__lane_cmpeq(__m256i v, __m256i needle) noexcept
{
  if constexpr ( micron::is_same_v<T, float> )
    return _mm256_castps_si256(_mm256_cmp_ps(_mm256_castsi256_ps(v), _mm256_castsi256_ps(needle), 0));
  else if constexpr ( micron::is_same_v<T, double> )
    return _mm256_castpd_si256(_mm256_cmp_pd(_mm256_castsi256_pd(v), _mm256_castsi256_pd(needle), 0));
  else if constexpr ( sizeof(T) == 1 )
    return _mm256_cmpeq_epi8(v, needle);
  else if constexpr ( sizeof(T) == 2 )
    return _mm256_cmpeq_epi16(v, needle);
  else if constexpr ( sizeof(T) == 4 )
    return _mm256_cmpeq_epi32(v, needle);
  else
    return _mm256_cmpeq_epi64(v, needle);
}

[[gnu::always_inline]] static inline __m256i
__lane_zero() noexcept
{
  return _mm256_setzero_si256();
}

[[gnu::always_inline]] static inline __m256i
__lane_or(__m256i a, __m256i b) noexcept
{
  return _mm256_or_si256(a, b);
}

[[gnu::always_inline]] static inline __lane_bits_t
__lane_bits(__m256i cmp) noexcept
{
  return static_cast<unsigned>(_mm256_movemask_epi8(cmp));
}

// all 32 movemask bits are lanes here, so a bare invert is exact
[[gnu::always_inline]] static inline __lane_bits_t
__lane_bits_ne(__m256i cmp) noexcept
{
  return ~__lane_bits(cmp);
}

#elif defined(__micron_x86_sse2)
#define __micron_scan_lanes 1

template<typename T> inline constexpr usize __lane_elems = 16 / sizeof(T);

using __lane_bits_t = unsigned;

template<typename T>
[[gnu::always_inline]] static inline __m128i
__lane_load(const T *q) noexcept
{
  return _mm_loadu_si128(reinterpret_cast<const __m128i *>(q));
}

template<typename T>
[[gnu::always_inline]] static inline __m128i
__lane_bcast(T ch) noexcept
{
  const auto nb = __elem_bits(ch);
  if constexpr ( sizeof(T) == 1 )
    return _mm_set1_epi8(static_cast<char>(nb));
  else if constexpr ( sizeof(T) == 2 )
    return _mm_set1_epi16(static_cast<short>(nb));
  else if constexpr ( sizeof(T) == 4 )
    return _mm_set1_epi32(static_cast<int>(nb));
  else
    return _mm_set1_epi64x(static_cast<long long>(nb));
}

template<typename T>
[[gnu::always_inline]] static inline __m128i
__lane_cmpeq(__m128i v, __m128i needle) noexcept
{
  if constexpr ( micron::is_same_v<T, float> )
    return _mm_castps_si128(_mm_cmpeq_ps(_mm_castsi128_ps(v), _mm_castsi128_ps(needle)));
  else if constexpr ( micron::is_same_v<T, double> )
    return _mm_castpd_si128(_mm_cmpeq_pd(_mm_castsi128_pd(v), _mm_castsi128_pd(needle)));
  else if constexpr ( sizeof(T) == 1 )
    return _mm_cmpeq_epi8(v, needle);
  else if constexpr ( sizeof(T) == 2 )
    return _mm_cmpeq_epi16(v, needle);
  else if constexpr ( sizeof(T) == 4 )
    return _mm_cmpeq_epi32(v, needle);
  else {
#if defined(__micron_x86_sse4_1)
    return _mm_cmpeq_epi64(v, needle);
#else
    // SSE2 has no 64-bit compare
    const __m128i h = _mm_cmpeq_epi32(v, needle);
    return _mm_and_si128(h, _mm_shuffle_epi32(h, 0xB1));
#endif
  }
}

[[gnu::always_inline]] static inline __m128i
__lane_zero() noexcept
{
  return _mm_setzero_si128();
}

[[gnu::always_inline]] static inline __m128i
__lane_or(__m128i a, __m128i b) noexcept
{
  return _mm_or_si128(a, b);
}

[[gnu::always_inline]] static inline __lane_bits_t
__lane_bits(__m128i cmp) noexcept
{
  return static_cast<unsigned>(_mm_movemask_epi8(cmp));
}

// only the low 16 movemask bits are lanes; mask before inverting or ctz finds bit 16
[[gnu::always_inline]] static inline __lane_bits_t
__lane_bits_ne(__m128i cmp) noexcept
{
  return (~__lane_bits(cmp)) & 0xFFFFu;
}

#elif defined(__micron_arch_arm_any) && defined(__micron_arm_neon)
#define __micron_scan_lanes 1

template<typename T> inline constexpr usize __lane_elems = 16 / sizeof(T);

using __lane_bits_t = u64;

// the 8-byte arms are AArch64-only
template<typename T>
[[gnu::always_inline]] static inline auto
__lane_load(const T *q) noexcept
{
  if constexpr ( sizeof(T) == 1 )
    return vld1q_u8(reinterpret_cast<const u8 *>(q));
  else if constexpr ( sizeof(T) == 2 )
    return vld1q_u16(reinterpret_cast<const u16 *>(q));
  else if constexpr ( sizeof(T) == 4 )
    return vld1q_u32(reinterpret_cast<const u32 *>(q));
#if defined(__micron_arch_arm64)
  else
    return vld1q_u64(reinterpret_cast<const u64 *>(q));
#endif
}

template<typename T>
[[gnu::always_inline]] static inline auto
__lane_bcast(T ch) noexcept
{
  const auto nb = __elem_bits(ch);
  if constexpr ( sizeof(T) == 1 )
    return vdupq_n_u8(nb);
  else if constexpr ( sizeof(T) == 2 )
    return vdupq_n_u16(nb);
  else if constexpr ( sizeof(T) == 4 )
    return vdupq_n_u32(nb);
#if defined(__micron_arch_arm64)
  else
    return vdupq_n_u64(nb);
#endif
}

template<typename T, typename V>
[[gnu::always_inline]] static inline uint8x16_t
__lane_cmpeq(V v, V needle) noexcept
{
  if constexpr ( micron::is_same_v<T, float> )
    return vreinterpretq_u8_u32(vceqq_f32(vreinterpretq_f32_u32(v), vreinterpretq_f32_u32(needle)));
#if defined(__micron_arch_arm64)
  else if constexpr ( micron::is_same_v<T, double> )
    return vreinterpretq_u8_u64(vceqq_f64(vreinterpretq_f64_u64(v), vreinterpretq_f64_u64(needle)));
#endif
  else if constexpr ( sizeof(T) == 1 )
    return vceqq_u8(v, needle);
  else if constexpr ( sizeof(T) == 2 )
    return vreinterpretq_u8_u16(vceqq_u16(v, needle));
  else if constexpr ( sizeof(T) == 4 )
    return vreinterpretq_u8_u32(vceqq_u32(v, needle));
#if defined(__micron_arch_arm64)
  else
    return vreinterpretq_u8_u64(vceqq_u64(v, needle));
#endif
}

[[gnu::always_inline]] static inline uint8x16_t
__lane_zero() noexcept
{
  return vdupq_n_u8(0);
}

[[gnu::always_inline]] static inline uint8x16_t
__lane_or(uint8x16_t a, uint8x16_t b) noexcept
{
  return vorrq_u8(a, b);
}

[[gnu::always_inline]] static inline __lane_bits_t
__lane_bits(uint8x16_t cmp) noexcept
{
  return vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(cmp), 4)), 0);
}

// all 64 bits of the narrowed word are lanes (4 per byte)
[[gnu::always_inline]] static inline __lane_bits_t
__lane_bits_ne(uint8x16_t cmp) noexcept
{
  return ~__lane_bits(cmp);
}

#endif

#if defined(__micron_scan_lanes)

#if defined(__micron_arch_arm_any) && !defined(__micron_arch_arm64)
template<typename T>
concept __lane_ok = __scan_width<T> && (sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4);
#else
template<typename T>
concept __lane_ok = __scan_width<T>;
#endif

// mask bit index -> element index
template<typename T>
[[gnu::always_inline]] static inline usize
__lane_lowest(__lane_bits_t m) noexcept
{
#if defined(__micron_arch_arm_any)
  return (static_cast<usize>(__builtin_ctzll(m)) >> 2) / sizeof(T);
#else
  return static_cast<usize>(__builtin_ctz(m)) / sizeof(T);
#endif
}

template<typename T>
[[gnu::always_inline]] static inline usize
__lane_highest(__lane_bits_t m) noexcept
{
#if defined(__micron_arch_arm_any)
  return ((63u - static_cast<usize>(__builtin_clzll(m))) >> 2) / sizeof(T);
#else
  return static_cast<usize>(31 - __builtin_clz(m)) / sizeof(T);
#endif
}

template<typename T>
[[gnu::always_inline]] static inline usize
__lane_popcount(__lane_bits_t m) noexcept
{
#if defined(__micron_arch_arm_any)
  return (static_cast<usize>(__builtin_popcountll(m)) >> 2) / sizeof(T);
#else
  return static_cast<usize>(_mm_popcnt_u32(m)) / sizeof(T);
#endif
}

#endif

template<typename T>
[[gnu::always_inline]] static inline usize
find_first_elem(const T *p, usize len, T ch) noexcept
{
  usize i = 0;
#if defined(__micron_scan_lanes)
  if constexpr ( __lane_ok<T> ) {
    constexpr usize EPV = __lane_elems<T>;
    const auto needle = __lane_bcast(ch);
    for ( ; len - i >= EPV; i += EPV ) {
      const __lane_bits_t m = __lane_bits(__lane_cmpeq<T>(__lane_load(p + i), needle));
      if ( m ) return i + __lane_lowest<T>(m);
    }
  }
#endif
  for ( ; i < len; ++i )
    if ( p[i] == ch ) return i;
  return len;
}

// first element not equal to ch
template<typename T>
[[gnu::always_inline]] static inline usize
find_first_ne_elem(const T *p, usize len, T ch) noexcept
{
  usize i = 0;
#if defined(__micron_scan_lanes)
  if constexpr ( __lane_ok<T> ) {
    constexpr usize EPV = __lane_elems<T>;
    const auto needle = __lane_bcast(ch);
    for ( ; len - i >= EPV; i += EPV ) {
      const __lane_bits_t m = __lane_bits_ne(__lane_cmpeq<T>(__lane_load(p + i), needle));
      if ( m ) return i + __lane_lowest<T>(m);
    }
  }
#endif
  for ( ; i < len; ++i )
    if ( !(p[i] == ch) ) return i;
  return len;
}

template<typename T>
[[gnu::always_inline]] static inline usize
find_last_elem(const T *p, usize len, T ch) noexcept
{
  usize i = len;
#if defined(__micron_scan_lanes)
  if constexpr ( __lane_ok<T> ) {
    constexpr usize EPV = __lane_elems<T>;
    const auto needle = __lane_bcast(ch);
    while ( i >= EPV ) {
      i -= EPV;
      const __lane_bits_t m = __lane_bits(__lane_cmpeq<T>(__lane_load(p + i), needle));
      if ( m ) return i + __lane_highest<T>(m);
    }
  }
#endif
  for ( usize j = i; j-- > 0; )
    if ( p[j] == ch ) return j;
  return len;
}

template<typename T>
[[gnu::always_inline]] static inline usize
find_last_ne_elem(const T *p, usize len, T ch) noexcept
{
  usize i = len;
#if defined(__micron_scan_lanes)
  if constexpr ( __lane_ok<T> ) {
    constexpr usize EPV = __lane_elems<T>;
    const auto needle = __lane_bcast(ch);
    while ( i >= EPV ) {
      i -= EPV;
      const __lane_bits_t m = __lane_bits_ne(__lane_cmpeq<T>(__lane_load(p + i), needle));
      if ( m ) return i + __lane_highest<T>(m);
    }
  }
#endif
  for ( usize j = i; j-- > 0; )
    if ( !(p[j] == ch) ) return j;
  return len;
}

template<typename T>
[[gnu::always_inline]] static inline usize
count_elem(const T *p, usize len, T ch) noexcept
{
  usize cnt = 0;
  usize i = 0;
#if defined(__micron_scan_lanes)
  if constexpr ( __lane_ok<T> ) {
    constexpr usize EPV = __lane_elems<T>;
    const auto needle = __lane_bcast(ch);
    for ( ; len - i >= EPV; i += EPV ) cnt += __lane_popcount<T>(__lane_bits(__lane_cmpeq<T>(__lane_load(p + i), needle)));
  }
#endif
  for ( ; i < len; ++i )
    if ( p[i] == ch ) ++cnt;
  return cnt;
}

// %%%%%%%%%%%%%%%%%%%%%%%
// set membership

#if defined(__micron_scan_lanes)
template<typename T>
[[gnu::always_inline]] static inline auto
__any_of_chunk(const T *q, const T *chars, usize k) noexcept
{
  const auto v = __lane_load(q);
  auto any = __lane_zero();
  for ( usize c = 0; c < k; ++c ) any = __lane_or(any, __lane_cmpeq<T>(v, __lane_bcast<T>(chars[c])));
  return any;
}
#endif

template<typename T>
[[gnu::always_inline]] static inline usize
find_first_of_elem(const T *p, usize len, const T *chars, usize k, usize pos) noexcept
{
  usize i = pos;
  if ( k == 0 || pos >= len ) return len;
#if defined(__micron_scan_lanes)
  if constexpr ( __lane_ok<T> ) {
    constexpr usize EPV = __lane_elems<T>;
    for ( ; len - i >= EPV; i += EPV ) {
      const __lane_bits_t m = __lane_bits(__any_of_chunk(p + i, chars, k));
      if ( m ) return i + __lane_lowest<T>(m);
    }
  }
#endif
  for ( ; i < len; ++i )
    for ( usize c = 0; c < k; ++c )
      if ( p[i] == chars[c] ) return i;
  return len;
}

template<typename T>
[[gnu::always_inline]] static inline usize
find_first_not_of_elem(const T *p, usize len, const T *chars, usize k, usize pos) noexcept
{
  usize i = pos;
  if ( pos >= len ) return len;
  if ( k == 0 ) return pos;
#if defined(__micron_scan_lanes)
  if constexpr ( __lane_ok<T> ) {
    constexpr usize EPV = __lane_elems<T>;
    for ( ; len - i >= EPV; i += EPV ) {
      const __lane_bits_t m = __lane_bits_ne(__any_of_chunk(p + i, chars, k));
      if ( m ) return i + __lane_lowest<T>(m);
    }
  }
#endif
  for ( ; i < len; ++i ) {
    bool in = false;
    for ( usize c = 0; c < k; ++c )
      if ( p[i] == chars[c] ) {
        in = true;
        break;
      }
    if ( !in ) return i;
  }
  return len;
}

template<typename T>
[[gnu::always_inline]] static inline usize
find_last_of_elem(const T *p, usize len, const T *chars, usize k) noexcept
{
  if ( k == 0 ) return len;
  usize i = len;
#if defined(__micron_scan_lanes)
  if constexpr ( __lane_ok<T> ) {
    constexpr usize EPV = __lane_elems<T>;
    while ( i >= EPV ) {
      i -= EPV;
      const __lane_bits_t m = __lane_bits(__any_of_chunk(p + i, chars, k));
      if ( m ) return i + __lane_highest<T>(m);
    }
  }
#endif
  for ( usize j = i; j-- > 0; )
    for ( usize c = 0; c < k; ++c )
      if ( p[j] == chars[c] ) return j;
  return len;
}

template<typename T>
[[gnu::always_inline]] static inline usize
find_last_not_of_elem(const T *p, usize len, const T *chars, usize k) noexcept
{
  if ( k == 0 ) return (len ? len - 1 : len);
  usize i = len;
#if defined(__micron_scan_lanes)
  if constexpr ( __lane_ok<T> ) {
    constexpr usize EPV = __lane_elems<T>;
    while ( i >= EPV ) {
      i -= EPV;
      const __lane_bits_t m = __lane_bits_ne(__any_of_chunk(p + i, chars, k));
      if ( m ) return i + __lane_highest<T>(m);
    }
  }
#endif
  for ( usize j = i; j-- > 0; ) {
    bool in = false;
    for ( usize c = 0; c < k; ++c )
      if ( p[j] == chars[c] ) {
        in = true;
        break;
      }
    if ( !in ) return j;
  }
  return len;
}

// A candidate must match both ends. Check the middle only for those
// candidates, in position order, including overlapping occurrences.
template<bool Reverse, typename T>
[[gnu::always_inline]] static inline usize
__find_substr(const T *h, usize hlen, const T *n, usize nlen) noexcept
{
  if ( nlen == 0 ) return Reverse ? hlen : 0;
  if ( nlen > hlen ) return hlen;
  if ( nlen == 1 ) return Reverse ? find_last_elem(h, hlen, n[0]) : find_first_elem(h, hlen, n[0]);

  const usize last = nlen - 1;
  usize begin = 0, end = hlen - last;
  auto equal_middle = [&](usize i) {
    for ( usize j = 1; j < last; ++j )
      if ( !(h[i + j] == n[j]) ) return false;
    return true;
  };
#if defined(__micron_scan_lanes)
  if constexpr ( __lane_ok<T> ) {
    constexpr usize width = __lane_elems<T>;
    constexpr unsigned bits = (sizeof(__lane_bits_t) * 8) / width;
    // SSE2 uses only half of its 32-bit mask.
    constexpr unsigned step = sizeof(__lane_bits_t) == 4 ? sizeof(T) : bits;
    constexpr __lane_bits_t one_per_lane = ~__lane_bits_t(0) / ((__lane_bits_t(1) << step) - 1);
    if constexpr ( !Reverse ) {
      begin = find_first_elem(h, end, n[0]);
      if ( begin == end ) return hlen;
    }
    const auto first_key = __lane_bcast(n[0]), last_key = __lane_bcast(n[last]);
    while ( end - begin >= width ) {
      const usize base = Reverse ? (end -= width) : begin;
      if constexpr ( !Reverse ) begin += width;
      const auto first = __lane_bits(__lane_cmpeq<T>(__lane_load(h + base), first_key));
      if ( !first ) continue;
      auto hits = first & __lane_bits(__lane_cmpeq<T>(__lane_load(h + base + last), last_key)) & one_per_lane;
      while ( hits ) {
        const usize lane = Reverse ? __lane_highest<T>(hits) : __lane_lowest<T>(hits);
        if ( equal_middle(base + lane) ) return base + lane;
        hits &= ~(__lane_bits_t(1) << (lane * step));
      }
    }
  }
#endif
  while ( begin < end ) {
    const usize i = Reverse ? --end : begin++;
    if ( h[i] == n[0] && h[i + last] == n[last] && equal_middle(i) ) return i;
  }
  return hlen;
}

template<typename T>
[[gnu::always_inline]] static inline usize
find_substr_elem(const T *h, usize hlen, const T *n, usize nlen) noexcept
{
  return __find_substr<false>(h, hlen, n, nlen);
}

template<typename T>
[[gnu::always_inline]] static inline usize
find_last_substr_elem(const T *h, usize hlen, const T *n, usize nlen) noexcept
{
  return __find_substr<true>(h, hlen, n, nlen);
}

template<typename T>
[[gnu::always_inline]] static inline int
lexcmp_elem(const T *a, usize alen, const T *b, usize blen) noexcept
{
  const usize common = alen < blen ? alen : blen;
  usize i = 0;
#if defined(__micron_scan_lanes)
  if constexpr ( __lane_ok<T> && micron::is_integral_v<T> ) {
    constexpr usize width = __lane_elems<T>;
    for ( ; common - i >= width; i += width ) {
      const auto diff = __lane_bits_ne(__lane_cmpeq<T>(__lane_load(a + i), __lane_load(b + i)));
      if ( diff ) {
        const usize pos = i + __lane_lowest<T>(diff);
        return a[pos] < b[pos] ? -1 : 1;
      }
    }
  }
#endif
  for ( ; i < common; ++i ) {
    if ( a[i] < b[i] ) return -1;
    if ( a[i] > b[i] ) return 1;
  }
  if ( alen < blen ) return -1;
  if ( alen > blen ) return 1;
  return 0;
}

template<typename T>
[[gnu::always_inline]] static inline void
to_lower_elem(T *p, usize len) noexcept
{
  usize i = 0;
#if defined(__micron_x86_avx2)
  if constexpr ( sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 ) {
    constexpr usize EPV = 32 / sizeof(T);
    for ( ; len - i >= EPV; i += EPV ) {
      __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(p + i));
      __m256i ge, le, delta, mask;
      if constexpr ( sizeof(T) == 1 ) {
        ge = _mm256_cmpgt_epi8(v, _mm256_set1_epi8('A' - 1));
        le = _mm256_cmpgt_epi8(_mm256_set1_epi8('Z' + 1), v);
        mask = _mm256_and_si256(ge, le);
        delta = _mm256_and_si256(mask, _mm256_set1_epi8(0x20));
      } else if constexpr ( sizeof(T) == 2 ) {
        ge = _mm256_cmpgt_epi16(v, _mm256_set1_epi16('A' - 1));
        le = _mm256_cmpgt_epi16(_mm256_set1_epi16('Z' + 1), v);
        mask = _mm256_and_si256(ge, le);
        delta = _mm256_and_si256(mask, _mm256_set1_epi16(0x20));
      } else {
        ge = _mm256_cmpgt_epi32(v, _mm256_set1_epi32('A' - 1));
        le = _mm256_cmpgt_epi32(_mm256_set1_epi32('Z' + 1), v);
        mask = _mm256_and_si256(ge, le);
        delta = _mm256_and_si256(mask, _mm256_set1_epi32(0x20));
      }
      _mm256_storeu_si256(reinterpret_cast<__m256i *>(p + i), _mm256_add_epi8(v, delta));
    }
  }
#endif
  for ( ; i < len; ++i ) {
    const auto c = static_cast<u64>(p[i]);
    if ( c >= 'A' && c <= 'Z' ) p[i] = static_cast<T>(c + 0x20);
  }
}

template<typename T>
[[gnu::always_inline]] static inline void
to_upper_elem(T *p, usize len) noexcept
{
  usize i = 0;
#if defined(__micron_x86_avx2)
  if constexpr ( sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 ) {
    constexpr usize EPV = 32 / sizeof(T);
    for ( ; len - i >= EPV; i += EPV ) {
      __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(p + i));
      __m256i ge, le, delta, mask;
      if constexpr ( sizeof(T) == 1 ) {
        ge = _mm256_cmpgt_epi8(v, _mm256_set1_epi8('a' - 1));
        le = _mm256_cmpgt_epi8(_mm256_set1_epi8('z' + 1), v);
        mask = _mm256_and_si256(ge, le);
        delta = _mm256_and_si256(mask, _mm256_set1_epi8(0x20));
      } else if constexpr ( sizeof(T) == 2 ) {
        ge = _mm256_cmpgt_epi16(v, _mm256_set1_epi16('a' - 1));
        le = _mm256_cmpgt_epi16(_mm256_set1_epi16('z' + 1), v);
        mask = _mm256_and_si256(ge, le);
        delta = _mm256_and_si256(mask, _mm256_set1_epi16(0x20));
      } else {
        ge = _mm256_cmpgt_epi32(v, _mm256_set1_epi32('a' - 1));
        le = _mm256_cmpgt_epi32(_mm256_set1_epi32('z' + 1), v);
        mask = _mm256_and_si256(ge, le);
        delta = _mm256_and_si256(mask, _mm256_set1_epi32(0x20));
      }
      _mm256_storeu_si256(reinterpret_cast<__m256i *>(p + i), _mm256_sub_epi8(v, delta));
    }
  }
#endif
  for ( ; i < len; ++i ) {
    const auto c = static_cast<u64>(p[i]);
    if ( c >= 'a' && c <= 'z' ) p[i] = static_cast<T>(c - 0x20);
  }
}

#if defined(__micron_scan_lanes)
template<typename T, usize... I>
[[gnu::always_inline]] static inline auto
__reverse_chunk(const T *p, micron::index_sequence<I...>) noexcept
{
  using U = micron::conditional_t<sizeof(T) == 1, u8, micron::conditional_t<sizeof(T) == 2, u16,
              micron::conditional_t<sizeof(T) == 4, u32, u64>>>;
  typedef U V __attribute__((vector_size(sizeof(T) * sizeof...(I))));
  V v;
  __builtin_memcpy(&v, p, sizeof(v));
  return __builtin_shufflevector(v, v, (sizeof...(I) - 1 - I)...);
}
#endif

template<typename T>
[[gnu::always_inline]] static inline void
reverse_elem(T *p, usize len) noexcept
{
  usize begin = 0, end = len;
#if defined(__micron_scan_lanes)
  if constexpr ( __lane_ok<T> ) {
    constexpr usize width = __lane_elems<T>;
    constexpr auto lanes = micron::make_index_sequence<width>{};
    while ( end - begin >= 2 * width ) {
      end -= width;
      const auto lo = __reverse_chunk(p + begin, lanes);
      const auto hi = __reverse_chunk(p + end, lanes);
      __builtin_memcpy(p + begin, &hi, sizeof(hi));
      __builtin_memcpy(p + end, &lo, sizeof(lo));
      begin += width;
    }
  }
#endif
  while ( end - begin > 1 ) {
    T t = p[begin];
    p[begin++] = p[--end];
    p[end] = t;
  }
}

enum class __byte_op { __xor, __and, __or };

template<__byte_op Op, typename V>
[[gnu::always_inline]] static inline V
__apply_byte_op(V x, V y) noexcept
{
  if constexpr ( Op == __byte_op::__xor )
    return static_cast<V>(x ^ y);
  else if constexpr ( Op == __byte_op::__and )
    return static_cast<V>(x & y);
  else
    return static_cast<V>(x | y);
}

template<__byte_op Op>
[[gnu::always_inline]] static inline void
__bytes_cycle(byte *dst, const byte *a, usize an, const byte *b, usize bn) noexcept
{
  if ( bn == 0 ) {
    for ( usize i = 0; i < an; ++i ) dst[i] = a[i];
    return;
  }
  usize i = 0;
#if defined(__micron_scan_lanes)
  constexpr usize width = __lane_elems<byte>;
  typedef byte V __attribute__((vector_size(width)));
  if ( bn == 1 ) {
    const byte key = b[0];
    for ( ; i < an; ++i ) dst[i] = __apply_byte_op<Op>(a[i], key);
    return;
  }
  if ( bn < width && an >= 2 * width ) {
    // At most bn different offsets into the repeating key. Expand only
    // enough for a full-width load from the last possible offset.
    byte expanded[2 * width];
    for ( usize j = 0; j < bn; ++j ) expanded[j] = b[j];
    for ( usize j = bn; j < width + bn; ++j ) expanded[j] = expanded[j - bn];
    const usize step = width % bn;
    usize offset = 0;
    for ( ; an - i >= width; i += width ) {
      V va, vb;
      __builtin_memcpy(&va, a + i, width);
      __builtin_memcpy(&vb, expanded + offset, width);
      const V vr = __apply_byte_op<Op>(va, vb);
      __builtin_memcpy(dst + i, &vr, width);
      offset += step;
      if ( offset >= bn ) offset -= bn;
    }
    for ( usize j = 0; j < an - i; ++j ) dst[i + j] = __apply_byte_op<Op>(a[i + j], expanded[offset + j]);
    return;
  }
#endif
  while ( i < an ) {
    const usize limit = bn < an - i ? bn : an - i;
    usize j = 0;
#if defined(__micron_scan_lanes)
    for ( ; limit - j >= width; j += width ) {
      V va, vb;
      __builtin_memcpy(&va, a + i + j, width);
      __builtin_memcpy(&vb, b + j, width);
      const V vr = __apply_byte_op<Op>(va, vb);
      __builtin_memcpy(dst + i + j, &vr, width);
    }
#endif
    for ( ; j < limit; ++j ) dst[i + j] = __apply_byte_op<Op>(a[i + j], b[j]);
    i += limit;
  }
}

[[gnu::always_inline]] static inline void
xor_bytes_cycle(byte *dst, const byte *a, usize an, const byte *b, usize bn) noexcept
{
  __bytes_cycle<__byte_op::__xor>(dst, a, an, b, bn);
}

[[gnu::always_inline]] static inline void
and_bytes_cycle(byte *dst, const byte *a, usize an, const byte *b, usize bn) noexcept
{
  __bytes_cycle<__byte_op::__and>(dst, a, an, b, bn);
}

[[gnu::always_inline]] static inline void
or_bytes_cycle(byte *dst, const byte *a, usize an, const byte *b, usize bn) noexcept
{
  __bytes_cycle<__byte_op::__or>(dst, a, an, b, bn);
}

};      // namespace simd

};      // namespace micron
