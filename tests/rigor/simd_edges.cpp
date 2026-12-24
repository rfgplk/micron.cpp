//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/memory/mman.hpp"
#include "../../src/simd.hpp"
#include "../snowball/snowball.hpp"

namespace
{
namespace s = micron::simd;

u32
next()
{
  static u32 seed = 0xd5237b1d;
  seed ^= seed << 13;
  seed ^= seed >> 17;
  seed ^= seed << 5;
  return seed;
}

bool
check_quake(const u32 *p, usize n, u32 num, u32 den)
{
  usize expected = n;
  for ( usize i = 1; i < n; ++i ) {
    if ( u64(p[i]) * den > u64(p[i - 1]) * num ) {
      expected = i - 1;
      break;
    }
  }
  return s::first_quake_violation(p, n, num, den) == expected;
}

bool
quake(u32 *end)
{
  constexpr u32 ratios[][2] = { { 0, 0 },
                                { 0, 1 },
                                { 1, 0 },
                                { 1, 3 },
                                { 1, 2 },
                                { 3, 4 },
                                { 1, 1 },
                                { 3, 2 },
                                { 0x7fffffffu, 0xffffffffu },
                                { 0x80000000u, 0xffffffffu },
                                { ~0u, ~0u - 1 },
                                { ~0u - 1, ~0u } };
  for ( usize n = 0; n <= 97; ++n ) {
    auto *p = end - n;
    for ( const auto &r : ratios ) {
      for ( usize i = 0; i < n; ++i ) p[i] = ~0u - i;
      if ( !check_quake(p, n, r[0], r[1]) ) return false;
      for ( usize i = 0; i < n; ++i ) p[i] = 1000 + (i * 37) % 410;
      if ( !check_quake(p, n, r[0], r[1]) ) return false;
      for ( usize i = 0; i < n; ++i ) p[i] = 0;
      if ( !check_quake(p, n, r[0], r[1]) ) return false;
      for ( usize i = 1; i < n; ++i ) {
        p[i] = ~0u;
        if ( !check_quake(p, n, r[0], r[1]) ) return false;
        p[i] = 0;
      }
    }
    for ( unsigned k = 0; k < 128; ++k ) {
      for ( usize i = 0; i < n; ++i ) p[i] = next();
      const u32 num = next(), den = next();
      if ( !check_quake(p, n, num, den) ) return false;
    }
  }
  return true;
}

template<typename T>
bool
ascii()
{
  alignas(64) T a[352], b[352];
  for ( usize off = 1; off <= 32 / sizeof(T); ++off ) {
    for ( usize n = 0; n <= 288; ++n ) {
      for ( usize i = 0; i < n; ++i ) {
        const u32 v = i < 256 ? i : (next() | 0x80008000u);
        a[off + i] = b[off + i] = static_cast<T>(v);
      }
      a[off - 1] = 'Z';
      a[off + n] = 'a';
      s::to_lower_elem(a + off, n);
      for ( usize i = off; i < off + n; ++i ) {
        if ( b[i] >= 'A' && b[i] <= 'Z' ) b[i] += 32;
        if ( a[i] != b[i] ) return false;
      }
      if ( a[off - 1] != 'Z' || a[off + n] != 'a' ) return false;
      s::to_upper_elem(a + off, n);
      for ( usize i = off; i < off + n; ++i ) {
        if ( b[i] >= 'a' && b[i] <= 'z' ) b[i] -= 32;
        if ( a[i] != b[i] ) return false;
      }
      if ( a[off - 1] != 'Z' || a[off + n] != 'a' ) return false;
    }
  }
  return true;
}

bool
boundaries(u8 *base, u8 *other, usize size)
{
  for ( usize n = 0; n <= 640; ++n ) {
    u8 *a = base + size - n;
    u8 *b = other + size - n;
    a[-1] = 'J';
    for ( usize i = 0; i < n; ++i ) a[i] = 'X';
    s::to_lower_elem(a, n);
    for ( usize i = 0; i < n; ++i )
      if ( a[i] != 'x' ) return false;
    s::to_upper_elem(a, n);
    for ( usize i = 0; i < n; ++i )
      if ( a[i] != 'X' ) return false;
    if ( a[-1] != 'J' ) return false;
#if defined(__micron_x86_sse2)
    if ( s::memset256(a, 1, n) != a || a[-1] != 'J' ) return false;
    for ( usize i = 0; i < n; ++i ) {
      if ( a[i] != 1 ) return false;
      b[i] = 1;
    }
    if ( s::memcmp256(a, b, n) != 0 ) return false;
    for ( usize i = 0; i < n; ++i ) {
      b[i] = 254;
      if ( i + 1 < n ) b[i + 1] = 0;
      if ( s::memcmp256(a, b, n) != -253 || s::memcmp256(b, a, n) != 253 ) return false;
      b[i] = 1;
      if ( i + 1 < n ) b[i + 1] = 1;
    }
    base[n] = 7;
    if ( s::amemset256(base, 1, n) != base || base[n] != 7 ) return false;
    if ( s::memcmp256(base, b, n) ) return false;
    for ( usize i = 0; i < n; ++i ) other[i] = 1;
    if ( s::amemcmp256(base, other, n) ) return false;
    if ( n ) {
      base[n - 1] = 9;
      if ( s::amemcmp256(base, other, n) != 8 ) return false;
    }
#else
    (void)b;
#endif
  }
  return true;
}

#if defined(__micron_x86_sse2)
bool
long_buffers()
{
  alignas(64) u32 a[1056], b[1056];
  for ( usize off = 0; off < 8; ++off ) {
    auto *p = a + 8 + off;
    auto *q = b + 8 - off;
    for ( usize n = 1024; n < 1032; ++n ) {
      p[-1] = p[n] = 99;
      if ( s::memset256(p, 0xd1, n) != p || p[-1] != 99 || p[n] != 99 ) return false;
      for ( usize i = 0; i < n; ++i ) q[i] = 0xd1d1d1d1;
      if ( s::memcmp256(p, q, n) ) return false;
      q[n - 1] ^= 0x01000000u;
      if ( s::memcmp256(p, q, n) != 1 ) return false;
    }
  }
  return true;
}
#endif
}      // namespace

int
main()
{
  constexpr usize page = 65536;
  auto *map = micron::mmap(nullptr, 5 * page, micron::prot_none, micron::map_anonymous | micron::map_private, -1, 0);
  sb::require(!micron::mmap_failed(map));
  auto *a = reinterpret_cast<u8 *>(map) + page;
  auto *b = a + 2 * page;
  sb::require(micron::mprotect(a, page, micron::prot_read | micron::prot_write) == 0);
  sb::require(micron::mprotect(b, page, micron::prot_read | micron::prot_write) == 0);
  sb::test_case("quake ratios and first violation at every position before an inaccessible page");
  sb::require(quake(reinterpret_cast<u32 *>(a + page)));
  sb::end_test_case();
  sb::test_case("ASCII preserves all nonletters, high bits and neighboring elements");
  sb::require(ascii<u8>() && ascii<i8>() && ascii<u16>() && ascii<i16>() && ascii<u32>() && ascii<i32>());
  sb::end_test_case();
  sb::test_case("bounded scans, first differing unsigned byte and fills at protected boundaries");
  sb::require(boundaries(a, b, page));
#if defined(__micron_x86_sse2)
  sb::require(long_buffers());
#endif
  sb::end_test_case();
  sb::require(micron::munmap(map, 5 * page) == 0);
  return 1;
}
