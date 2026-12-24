//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../type_traits.hpp"
#include "../types.hpp"

namespace micron::__impl
{
template<typename R, typename E>
constexpr R
__mean_small(umax_t sum, usize count) noexcept
{
  using Total = micron::conditional_t<micron::is_signed_v<E>, max_t, umax_t>;
  if constexpr ( micron::is_integral_v<R> )
    return static_cast<R>(static_cast<Total>(sum) / static_cast<Total>(count));
  else
    return static_cast<R>(static_cast<Total>(sum)) / static_cast<R>(count);
}

// sum() returns umax_t modulo 2^64. A mean needs the sign and carries even when the sum wraps.
struct __integer_total {
  u64 low = 0;
  i64 high = 0;

  template<typename T>
  constexpr void
  add(T x) noexcept
  {
    const auto term = static_cast<u64>(x);
    low += term;
    high += low < term;
    if constexpr ( micron::is_signed_v<T> ) high -= x < 0;
  }

  template<typename R>
  constexpr R
  mean(usize count) const noexcept
  {
    if constexpr ( micron::is_integral_v<R> ) {
      // The quotient fits in one word because every input does.
      const u64 magnitude = high < 0 ? 0 - low : low;
      u64 rem = high < 0 ? ~static_cast<u64>(high) + (low == 0) : static_cast<u64>(high);
      u64 q = 0;
      if ( !rem ) {
        q = magnitude / count;
      } else {
        for ( unsigned i = 64; i; --i ) {
          const bool carry = rem >> 63;
          rem = (rem << 1) | ((magnitude >> (i - 1)) & 1);
          const bool bit = carry || rem >= count;
          if ( bit ) rem -= count;
          q = (q << 1) | bit;
        }
      }
      return static_cast<R>(high < 0 ? 0 - q : q);
    }
    // Use a signed remainder so that a small negative sum survives rounding.
    const auto rem = static_cast<i64>(low);
    const auto blocks = high + (rem < 0);
    using F = micron::conditional_t<micron::is_floating_point_v<R>, R, flong>;
    return static_cast<R>((static_cast<F>(blocks) * F(0x1p64) + static_cast<F>(rem)) / static_cast<F>(count));
  }
};
}      // namespace micron::__impl
