//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "gpu.hpp"

namespace gpu_sort_reference
{
inline u64 state = 0x9545abcddcba5495ull;

inline u64
random_word()
{
  state ^= state << 13;
  state ^= state >> 7;
  return state ^= state << 17;
}

template<class T> using bits = micron::conditional_t<sizeof(T) == 4, u32, u64>;

template<class T>
T
sample(usize i)
{
  const auto x = static_cast<bits<T>>(random_word());
  if constexpr ( micron::is_floating_point_v<T> ) {
    constexpr bits<T> sign = bits<T>{ 1 } << (8 * sizeof(T) - 1);
    constexpr bits<T> inf = sizeof(T) == 4 ? 0x7f800000u : 0x7ff0000000000000ull;
    const bits<T> edge[] = { 0, sign, 1, sign + 1, inf, sign + inf, inf + 1 + x % 1000, sign + inf + 1 + static_cast<bits<T>>(i) };
    if ( i % 2 ) return __builtin_bit_cast(T, edge[x % 8]);
  } else {
    if ( i % 5 == 0 ) return micron::numeric_limits<T>::min();
    if ( i % 5 == 1 ) return micron::numeric_limits<T>::max();
  }
  return __builtin_bit_cast(T, x);
}

template<class T>
bool
less(T a, T b)
{
  if constexpr ( micron::is_floating_point_v<T> ) {
    if ( __builtin_isnan(b) ) return !__builtin_isnan(a);
  }
  return a < b;
}

template<class T>
void
reference(T *values, T *tmp, usize n)
{
  if ( n < 2 ) return;
  const usize m = n / 2;
  reference(values, tmp, m);
  reference(values + m, tmp, n - m);
  usize i = 0, j = m;
  for ( usize k = 0; k < n; ++k ) tmp[k] = (j < n && (i == m || less(values[j], values[i]))) ? values[j++] : values[i++];
  for ( usize k = 0; k < n; ++k ) values[k] = tmp[k];
}

template<class T>
void
compare(const T *got, const T *expected, usize n)
{
  for ( usize i = 0; i < n; ++i ) {
    if ( __builtin_bit_cast(bits<T>, got[i]) != __builtin_bit_cast(bits<T>, expected[i]) ) {
      sb::print("sort mismatch at ", i, " length ", n, " actual bits ", __builtin_bit_cast(bits<T>, got[i]), " expected bits ",
                __builtin_bit_cast(bits<T>, expected[i]));
      require_true(false);
    }
  }
}

}      // namespace gpu_sort_reference
