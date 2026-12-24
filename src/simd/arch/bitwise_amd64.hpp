//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__arch.hpp"
#include "../namespace.hpp"

namespace micron
{
namespace simd
{

inline usize
find_first_set_128(const void *_ptr, usize len, const char b)
{
  const unsigned char *ptr = static_cast<const unsigned char *>(_ptr);
  i128 char_reg = _mm_set1_epi8(b);
  usize i = 0;
  auto compare = [&](usize offset) {
    return _mm_cmpeq_epi8(_mm_loadu_si128(reinterpret_cast<const i128 *>(ptr + offset)), char_reg);
  };
  for ( ; len - i >= 64; i += 64 ) {
    const auto lo = compare(i) | compare(i + 16);
    const auto hi = compare(i + 32) | compare(i + 48);
    if ( _mm_movemask_epi8(lo | hi) != 0 ) break;
  }
  for ( ; len - i >= 16; i += 16 ) {
    i128 chunk = _mm_loadu_si128(reinterpret_cast<const i128 *>(ptr + i));
    i128 cmp = _mm_cmpeq_epi8(chunk, char_reg);
    int mask = _mm_movemask_epi8(cmp);
    if ( mask ) return i + static_cast<usize>(__builtin_ctz(static_cast<unsigned int>(mask)));
  }
  for ( ; i < len; ++i )
    if ( ptr[i] == static_cast<unsigned char>(b) ) return i;
  return len;
}

inline usize
find_first_set_256(const void *_ptr, usize len, const char b)
{
#if defined(__micron_x86_avx2)
  const unsigned char *ptr = static_cast<const unsigned char *>(_ptr);
  i256 char_reg = _mm256_set1_epi8(b);
  usize i = 0;
  auto compare = [&](usize offset) {
    return _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const i256 *>(ptr + offset)), char_reg);
  };
  for ( ; len - i >= 128; i += 128 ) {
    const auto lo = compare(i) | compare(i + 32);
    const auto hi = compare(i + 64) | compare(i + 96);
    if ( _mm256_movemask_epi8(lo | hi) != 0 ) break;
  }
  for ( ; len - i >= 32; i += 32 ) {
    i256 chunk = _mm256_loadu_si256(reinterpret_cast<const i256 *>(ptr + i));
    i256 cmp = _mm256_cmpeq_epi8(chunk, char_reg);
    int mask = _mm256_movemask_epi8(cmp);
    if ( mask ) return i + static_cast<usize>(__builtin_ctz(static_cast<unsigned int>(mask)));
  }
  for ( ; i < len; ++i )
    if ( ptr[i] == static_cast<unsigned char>(b) ) return i;
  return len;
#else
  return find_first_set_128(_ptr, len, b);
#endif
}

inline usize
count_set_128(const void *_ptr, usize len, const char b)
{
  const unsigned char *ptr = static_cast<const unsigned char *>(_ptr);
  i128 char_reg = _mm_set1_epi8(b);
  usize i = 0;
  usize cnt = 0;
  for ( ; len - i >= 16; i += 16 ) {
    i128 chunk = _mm_loadu_si128(reinterpret_cast<const i128 *>(ptr + i));
    i128 cmp = _mm_cmpeq_epi8(chunk, char_reg);
    cnt += static_cast<usize>(_mm_popcnt_u32(static_cast<unsigned int>(_mm_movemask_epi8(cmp))));
  }
  for ( ; i < len; ++i )
    if ( ptr[i] == static_cast<unsigned char>(b) ) ++cnt;
  return cnt;
}

inline usize
count_set_256(const void *_ptr, usize len, const char b)
{
#if defined(__micron_x86_avx2)
  const unsigned char *ptr = static_cast<const unsigned char *>(_ptr);
  i256 char_reg = _mm256_set1_epi8(b);
  usize i = 0;
  usize cnt = 0;
  for ( ; len - i >= 32; i += 32 ) {
    i256 chunk = _mm256_loadu_si256(reinterpret_cast<const i256 *>(ptr + i));
    i256 cmp = _mm256_cmpeq_epi8(chunk, char_reg);
    cnt += static_cast<usize>(_mm_popcnt_u32(static_cast<unsigned int>(_mm256_movemask_epi8(cmp))));
  }
  for ( ; i < len; ++i )
    if ( ptr[i] == static_cast<unsigned char>(b) ) ++cnt;
  return cnt;
#else
  return count_set_128(_ptr, len, b);
#endif
}

inline bool
any_set_128(const void *_ptr, usize len, const char b)
{
  const unsigned char *ptr = static_cast<const unsigned char *>(_ptr);
  i128 char_reg = _mm_set1_epi8(b);
  usize i = 0;
  auto compare = [&](usize offset) {
    return _mm_cmpeq_epi8(_mm_loadu_si128(reinterpret_cast<const i128 *>(ptr + offset)), char_reg);
  };
  for ( ; len - i >= 64; i += 64 ) {
    const auto lo = compare(i) | compare(i + 16);
    const auto hi = compare(i + 32) | compare(i + 48);
    if ( _mm_movemask_epi8(lo | hi) != 0 ) return true;
  }
  for ( ; len - i >= 16; i += 16 ) {
    i128 chunk = _mm_loadu_si128(reinterpret_cast<const i128 *>(ptr + i));
    i128 cmp = _mm_cmpeq_epi8(chunk, char_reg);

    if ( _mm_movemask_epi8(cmp) ) return true;
  }
  // scalar tail
  for ( ; i < len; ++i )
    if ( ptr[i] == static_cast<unsigned char>(b) ) return true;
  return false;
}

inline bool
any_set_256(const void *_ptr, usize len, const char b)
{
#if defined(__micron_x86_avx2)
  const unsigned char *ptr = static_cast<const unsigned char *>(_ptr);
  i256 char_reg = _mm256_set1_epi8(b);
  usize i = 0;
  auto compare = [&](usize offset) {
    return _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const i256 *>(ptr + offset)), char_reg);
  };
  for ( ; len - i >= 128; i += 128 ) {
    const auto lo = compare(i) | compare(i + 32);
    const auto hi = compare(i + 64) | compare(i + 96);
    if ( _mm256_movemask_epi8(lo | hi) != 0 ) return true;
  }
  for ( ; len - i >= 32; i += 32 ) {
    i256 chunk = _mm256_loadu_si256(reinterpret_cast<const i256 *>(ptr + i));
    i256 cmp = _mm256_cmpeq_epi8(chunk, char_reg);

    if ( _mm256_movemask_epi8(cmp) ) return true;
  }
  // scalar tail
  for ( ; i < len; ++i )
    if ( ptr[i] == static_cast<unsigned char>(b) ) return true;
  return false;
#else
  return any_set_128(_ptr, len, b);
#endif
}

inline bool
all_set_128(const void *_ptr, usize len, const char b)
{
  const unsigned char *ptr = static_cast<const unsigned char *>(_ptr);
  i128 char_reg = _mm_set1_epi8(b);
  usize i = 0;
  auto compare = [&](usize offset) {
    return _mm_cmpeq_epi8(_mm_loadu_si128(reinterpret_cast<const i128 *>(ptr + offset)), char_reg);
  };
  for ( ; len - i >= 64; i += 64 ) {
    const auto lo = compare(i) & compare(i + 16);
    const auto hi = compare(i + 32) & compare(i + 48);
    if ( _mm_movemask_epi8(lo & hi) != 0xFFFF ) return false;
  }
  for ( ; len - i >= 16; i += 16 ) {
    i128 chunk = _mm_loadu_si128(reinterpret_cast<const i128 *>(ptr + i));
    i128 cmp = _mm_cmpeq_epi8(chunk, char_reg);

    if ( _mm_movemask_epi8(cmp) != 0xFFFF ) return false;
  }
  // scalar tail
  for ( ; i < len; ++i )
    if ( ptr[i] != static_cast<unsigned char>(b) ) return false;
  return true;
}

inline bool
all_set_256(const void *_ptr, usize len, const char b)
{
#if defined(__micron_x86_avx2)
  const unsigned char *ptr = static_cast<const unsigned char *>(_ptr);
  i256 char_reg = _mm256_set1_epi8(b);
  usize i = 0;
  auto compare = [&](usize offset) {
    return _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const i256 *>(ptr + offset)), char_reg);
  };
  for ( ; len - i >= 128; i += 128 ) {
    const auto lo = compare(i) & compare(i + 32);
    const auto hi = compare(i + 64) & compare(i + 96);
    if ( _mm256_movemask_epi8(lo & hi) != -1 ) return false;
  }
  for ( ; len - i >= 32; i += 32 ) {
    i256 chunk = _mm256_loadu_si256(reinterpret_cast<const i256 *>(ptr + i));
    i256 cmp = _mm256_cmpeq_epi8(chunk, char_reg);

    if ( _mm256_movemask_epi8(cmp) != (int)0xFFFFFFFF ) return false;
  }
  // scalar tail
  for ( ; i < len; ++i )
    if ( ptr[i] != static_cast<unsigned char>(b) ) return false;
  return true;
#else
  return all_set_128(_ptr, len, b);
#endif
}

inline bool
none_set_128(const void *_ptr, usize len, const char b)
{
  return !any_set_128(_ptr, len, b);
}

inline bool
none_set_256(const void *_ptr, usize len, const char b)
{
  return !any_set_256(_ptr, len, b);
}

};      // namespace simd
};      // namespace micron
