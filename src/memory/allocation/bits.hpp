#pragma once

#include "../../except.hpp"
#include "kmemory.hpp"

namespace micron
{
template<usize Sz = page_size>
constexpr inline usize
to_page(usize n)
{
  static_assert(Sz != 0, "to_page: page size must be nonzero");
  if ( n % Sz == 0 ) return n;
  const usize padding = Sz - n % Sz;
  if ( n > static_cast<usize>(-1) - padding ) exc<except::length_error>("to_page: size overflow");
  n += padding;
  return n;
}

template<u32 G>
inline constexpr usize
to_granularity(usize n)
{
  return n == 0 ? G : to_page<G>(n);
}
};      // namespace micron
