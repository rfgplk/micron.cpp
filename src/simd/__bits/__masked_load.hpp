//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../type_traits.hpp"
#include "../../types.hpp"

namespace micron::simd::__bits
{

// Inactive lanes may cross the end of a mapping. A load followed by a
// bitwise AND would still access those addresses.
template<typename B, typename F, typename M>
[[gnu::always_inline]] inline B
__maskload(const F *ptr, M mask) noexcept
{
  using S = micron::conditional_t<sizeof(F) == 4, i32, i64>;
  static_assert(sizeof(B) == sizeof(M));
  constexpr usize lanes = sizeof(B) / sizeof(F);
  S bits[lanes], out[lanes] = {};
  __builtin_memcpy(bits, &mask, sizeof(bits));
  for ( usize i = 0; i < lanes; ++i )
    if ( bits[i] < 0 ) __builtin_memcpy(out + i, ptr + i, sizeof(F));
  return __builtin_bit_cast(B, out);
}

template<typename Index, int Scale, bool Masked = false, typename B, typename F, typename I>
[[gnu::always_inline]] inline B
__gather(B src, const F *base, I indices, B mask = B{}) noexcept
{
  static_assert(Scale == 1 || Scale == 2 || Scale == 4 || Scale == 8);
  using S = micron::conditional_t<sizeof(F) == 4, i32, i64>;
  constexpr usize lanes = sizeof(B) / sizeof(F);
  constexpr usize count = sizeof(I) / sizeof(Index);
  Index offsets[count];
  S bits[lanes], out[lanes];
  __builtin_memcpy(offsets, &indices, sizeof(offsets));
  __builtin_memcpy(bits, &mask, sizeof(bits));
  __builtin_memcpy(out, &src, sizeof(out));
  for ( usize i = 0; i < lanes; ++i ) {
    if ( i >= count ) {
      out[i] = 0;
    } else if ( !Masked || bits[i] < 0 ) {
      const auto address = reinterpret_cast<uintptr_t>(base) + static_cast<uintptr_t>(offsets[i]) * Scale;
      __builtin_memcpy(out + i, reinterpret_cast<const void *>(address), sizeof(F));
    }
  }
  return __builtin_bit_cast(B, out);
}

};      // namespace micron::simd::__bits
