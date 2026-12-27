//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../types.hpp"

namespace micron::__impl::__digits
{
struct __prefix16 {
  u64 mantissa;
  u32 point;
};

inline constexpr bool
__scalar16(const char *source, __prefix16 &value) noexcept
{
  u64 mantissa = 0;
  u32 point = 16;
  for ( u32 i = 0; i < 16; ++i ) {
    if ( source[i] == '.' && point == 16 ) {
      point = i;
      continue;
    }
    const u32 digit = static_cast<u8>(source[i]) - static_cast<u32>('0');
    if ( digit > 9 ) return false;
    mantissa = mantissa * 10 + digit;
  }
  value = { mantissa, point };
  return true;
}

struct __block16 {
  u64 low, high;
};

// Little-endian byte deletion. The vacated last byte becomes a raw zero digit.
inline __block16
__compact16(__block16 value, u32 point) noexcept
{
  if ( point < 8 ) {
    const u64 mask = (u64{ 1 } << (point * 8)) - 1;
    value.low = (value.low & mask) | ((value.low >> 8) & ~mask) | (value.high << 56);
    value.high >>= 8;
  } else {
    const u64 mask = (u64{ 1 } << ((point - 8) * 8)) - 1;
    value.high = (value.high & mask) | ((value.high >> 8) & ~mask);
  }
  return value;
}
};      // namespace micron::__impl::__digits

namespace micron
{
struct decimal_digits8 {
  u32 value;
  u32 count;
};

namespace __impl::__digits
{
inline decimal_digits8
__prefix8(u64 word) noexcept
{
  // NOTE: carries cannot affect the first failing byte
  const u64 bad = ((word + 0x4646464646464646ull) | (word - 0x3030303030303030ull)) & 0x8080808080808080ull;
  const u32 n = bad ? static_cast<u32>(__builtin_ctzll(bad)) / 8 : 8;
  if ( !n ) return {};
  word = (word << ((8 - n) * 8)) & 0x0f0f0f0f0f0f0f0full;
  const u64 pairs = word * 10 + (word >> 8);
  constexpr u64 mask = 0x000000ff000000ffull;
  const u64 high = (pairs & mask) * ((1000000ull << 32) + 100);
  const u64 low = ((pairs >> 16) & mask) * ((10000ull << 32) + 1);
  return { static_cast<u32>((high + low) >> 32), n };
}
}

// NOTE: consume the leading decimal digits in at most eight bytes
template<typename T>
  requires(sizeof(T) == 1)
inline constexpr decimal_digits8
read_decimal_digits8(const T *p, usize size) noexcept
{
  if !consteval {
    if ( size >= 8 ) {
      u64 word;
      __builtin_memcpy(&word, p, 8);
#if defined(__micron_endian_big)
      word = __builtin_bswap64(word);
#endif
      return __impl::__digits::__prefix8(word);
    }
  }
  decimal_digits8 result{};
  while ( result.count < 8 && result.count < size ) {
    const u32 digit = static_cast<u8>(p[result.count]) - static_cast<u32>('0');
    if ( digit > 9 ) break;
    result.value = 10 * result.value + digit;
    ++result.count;
  }
  return result;
}
}
