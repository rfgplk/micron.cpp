//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "array/array.hpp"
#include "bits.hpp"
#include "endian.hpp"
#include "memory/cmemory.hpp"
#include "slice.hpp"
#include "sum.hpp"
#include "vector/vector.hpp"

namespace micron::object_file
{

using text = raw_slice<const char>;
template<typename T> using result = option<T, const char *>;

struct limits {
  u64 records = 2ull << 20;
  u64 strings = 64ull << 20;
  u64 steps = 32ull << 20;

  constexpr bool
  take(u64 count = 1)
  {
    if ( count > records ) return false;
    records -= count;
    return true;
  }

  constexpr bool
  work(u64 count = 1)
  {
    if ( count > steps ) return false;
    steps -= count;
    return true;
  }
};

// NOTE: views borrow their backing bytes, including names reconstructed by the image
struct view {
  const u8 *ptr = nullptr;
  usize len = 0;
  bool big = false;

  constexpr bool
  has(u64 at, u64 n) const
  {
    return ptr && at <= len && n <= len - at;
  }

  constexpr bool
  table(u64 at, u64 n, u64 stride) const
  {
    return has(at, 0) && stride && n <= (len - at) / stride;
  }

  constexpr view
  part(u64 at, u64 n) const
  {
    return has(at, n) ? view{ ptr + at, static_cast<usize>(n), big } : view{};
  }

  constexpr view
  tail(u64 at) const
  {
    return at <= len ? part(at, len - at) : view{};
  }

  constexpr u8
  b(u64 at) const
  {
    return has(at, 1) ? ptr[at] : 0;
  }

  template<typename T>
    requires(micron::is_unsigned_v<T> && sizeof(T) <= 8)
  constexpr T
  get(u64 at) const
  {
    if ( !has(at, sizeof(T)) ) return 0;
    T n = 0;
    if !consteval {
      if constexpr ( sizeof(T) > 1 && byte_order != pdp_endian ) {
        micron::bytecpy(&n, ptr + at, sizeof(T));
        return big == is_big_endian ? n : micron::bswap(n);
      }
    }
    for ( usize i = 0; i < sizeof(T); ++i ) n |= static_cast<T>(ptr[at + i]) << (8 * (big ? sizeof(T) - 1 - i : i));
    return n;
  }

  constexpr u16
  w(u64 at) const
  {
    return get<u16>(at);
  }

  constexpr u32
  d(u64 at) const
  {
    return get<u32>(at);
  }

  constexpr u64
  q(u64 at) const
  {
    return get<u64>(at);
  }

  constexpr u64
  word(u64 at, bool wide) const
  {
    return wide ? q(at) : d(at);
  }

  text
  fixed(u64 at, usize width) const
  {
    if ( !has(at, width) ) return {};
    const auto *start = ptr + at;
    const auto *zero = micron::memchr<u8>(start, 0, width);
    return { reinterpret_cast<const char *>(start), zero ? static_cast<usize>(zero - start) : width };
  }

  text
  string(u64 at, limits &budget) const
  {
    if ( !ptr || at >= len ) return {};
    const usize n = len - at < budget.strings ? len - at : budget.strings;
    const auto name = fixed(at, n);
    if ( name.len == n ) return {};
    budget.strings -= name.len + 1;
    return name;
  }

  constexpr bool
  leb(u64 &at, u64 &value, bool sign = false) const
  {
    value = 0;
    for ( unsigned shift = 0; shift < 64 && at < len; shift += 7 ) {
      const u8 x = b(at++);
      if ( shift == 63 && x != 0 && x != (sign ? 127 : 1) ) return false;
      value |= static_cast<u64>(x & 127) << shift;
      if ( x < 128 ) {
        if ( sign && (x & 64) && shift < 57 ) value |= ~u64{ 0 } << (shift + 7);
        return true;
      }
    }
    return false;
  }
};

template<usize N>
inline bool
equal(text s, const char (&name)[N])
{
  return s.len == N - 1 && (!s.len || micron::memcmp<char>(s.ptr, name, s.len) == 0);
}

constexpr bool
add(u64 &a, u64 b)
{
  if ( b > ~u64{ 0 } - a ) return false;
  a += b;
  return true;
}

constexpr bool
extent(u64 addr, u64 size, bool wide)
{
  return wide ? size <= ~u64{ 0 } - addr : addr < 0x100000000ull && size <= 0x100000000ull - addr;
}

}      // namespace micron::object_file
