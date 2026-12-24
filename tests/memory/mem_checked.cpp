//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

// Link without the allocator or snowball to exercise the standalone memory headers.
#include "../../src/memory/memory.hpp"

namespace
{
constexpr bool
checked_strings()
{
  using error = micron::str_error;
  char out[8]{};
  const char partial[] = { 'x', 'y' };
  const char32_t wide[] = { 0x80000000u, 0 };
  const char32_t different[] = { 0x161, 0 };
  if ( micron::strcmp(wide, U"1") <= 0 || micron::strncmp("a", different, 1) >= 0 ) return false;
  if ( micron::strnstr("a", different, 8) ) return false;
  if ( micron::sstrcpy(out, 8, partial, 2) != error::buffer_overflow || out[2] ) return false;
  if ( micron::sstrcpy(out, 8, "xy", 3) != error::ok || out[2] ) return false;
  if ( micron::sstrncat(out, 8, partial, 2, 2) != error::ok || out[4] ) return false;
  if ( micron::sstrcat(out, 8, partial, 2) != error::buffer_overflow || out[6] ) return false;
  if ( micron::sstrncpy(out, 8, partial, 2, 3) != error::buffer_overflow || out[2] ) return false;
  if ( micron::sstrcpy(out, 8, out + 1, 7) != error::overlap_detected ) return false;
  const char *found = nullptr;
  if ( micron::sstrstr(partial, 2, "abc", 4, &found) != error::buffer_overflow ) return false;
  return true;
}

static_assert(checked_strings());

template<usize Bytes, typename Set, typename Compare>
bool
fixed_size(Set set, Compare cmp)
{
  alignas(64) byte data[160]{};
  for ( usize offset = 1; offset <= 8; ++offset ) {
    byte *a = data + offset;
    byte *b = a + 80;
    set(a, 0x7f);
    set(b, 0x7f);
    if ( a[-1] || b[-1] || a[Bytes] || b[Bytes] || cmp(a, b) ) return false;
    for ( usize i = 0; i < Bytes; ++i ) {
      if ( a[i] != 0x7f ) return false;
      a[i] = 0xff;
      if ( cmp(a, b) <= 0 || cmp(b, a) >= 0 ) return false;
      a[i] = 0x7f;
    }
    set(a, 0);
    set(b, 0);
  }
  return true;
}
}      // namespace

int
main()
{
  if ( !checked_strings() ) return 2;
  if ( !fixed_size<8>(micron::memset_8b<byte>, micron::memcmp_8b<byte>) ) return 3;
  if ( !fixed_size<16>(micron::memset_16b<byte>, micron::memcmp_16b<byte>) ) return 4;
  if ( !fixed_size<32>(micron::memset_32b<byte>, micron::memcmp_32b<byte>) ) return 5;
  if ( !fixed_size<64>(micron::memset_64b<byte>, micron::memcmp_64b<byte>) ) return 6;
  if ( !fixed_size<8>(micron::byteset_8b<byte>, micron::bytecmp_8b) ) return 7;
  if ( !fixed_size<16>(micron::byteset_16b<byte>, micron::bytecmp_16b) ) return 8;
  if ( !fixed_size<32>(micron::byteset_32b<byte>, micron::bytecmp_32b) ) return 9;
  if ( !fixed_size<64>(micron::byteset_64b<byte>, micron::bytecmp_64b) ) return 10;

  word a[32]{}, b[32]{};
  a[3] = 1;
  if ( micron::wordcmp_4w(a, b) <= 0 || micron::wordcmp_8w(b, a) >= 0 ) return 11;
  if ( micron::wordcmp_16w(a, b) <= 0 || micron::wordcmp_32w(b, a) >= 0 ) return 12;
  if ( !micron::rstypeset(a[0], word{ 5 }, 4) || a[3] != 5 ) return 13;
  if ( !micron::rswordset(b[0], 4, 4) || b[3] != 4 ) return 14;
  if ( micron::rsmemcmp<word>(a[0], b[0], 4) <= 0 || micron::scmemcmp_safe<4, word>(b, a) >= 0 ) return 15;
  if ( micron::smemcmp<word>(a, b, ~u64{ 0 }) != micron::numeric_limits<i64>::min() ) return 16;
  if ( micron::swordset(a, 0, ~u64{ 0 }) || micron::smemset<word, 0>(a, 0, 1) ) return 17;
  if ( !micron::rscmemcpy<2>(b[0], a[0]) || b[1] != 5 ) return 18;
  if ( micron::smemcpy(a, b, ~u64{ 0 }) || micron::smemmove(a, b, ~u64{ 0 }) ) return 19;
  byte sample[] = { 1, 2, 3, 4 };
  byte *p = sample;
  if ( micron::memchr(p, 3, 4) != p + 2 || micron::memchr(sample, 2, 4) != p + 1 || micron::memchr(*p, 4, 4) != p + 3 ) return 20;
  return 1;
}
