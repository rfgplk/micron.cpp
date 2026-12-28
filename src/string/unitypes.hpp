//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../types.hpp"

#include "../numerics.hpp"

namespace micron
{

static const usize npos = numeric_limits<usize>::max();

namespace __impl
{
template<typename T, typename F>
inline bool
__same_code_unit(T a, F b)
{
  if constexpr ( sizeof(T) < sizeof(F) )
    return static_cast<F>(a) == b;
  else
    return a == static_cast<T>(b);
}

template<typename T, typename F>
inline bool
__equal_units(const T *a, const F *b, usize n)
{
  for ( usize i = 0; i < n; ++i )
    if ( !__same_code_unit(a[i], b[i]) ) return false;
  return true;
}

template<typename S, typename F>
inline usize
__string_find(const S &s, const F *needle, usize n, usize pos = 0)
{
  using T = typename S::value_type;
  if constexpr ( sizeof(T) == sizeof(F) ) {
    return s.find_substr(reinterpret_cast<const T *>(needle), n, pos);
  } else {
    if ( !n || n > s.size() ) return npos;
    const auto *p = s.data();
    for ( ; pos <= s.size() - n; ++pos ) {
      if ( __equal_units(p + pos, needle, n) ) return pos;
    }
    return npos;
  }
}
}
};

using const_schar = const char;
using schar = char;      // TODO: think about removing this
using wide = wchar_t;
using unicode8 = char8_t;
using unicode16 = char16_t;
using unicode32 = char32_t;

constexpr const char _null_str[1] = "";
constexpr const wide _null_wstr[1] = L"";
constexpr const char8_t _null_u8str[1] = u8"";
constexpr const unicode16 _null_u16str[1] = u"";
constexpr const unicode32 _null_u32str[1] = U"";
