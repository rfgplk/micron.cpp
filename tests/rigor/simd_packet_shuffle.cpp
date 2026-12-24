//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/simd/simd.hpp"

namespace s = micron::simd;

template<typename P>
bool
shuffle_bytes()
{
  using V = typename P::bit_width;

  struct block {
    u8 data[sizeof(V)];
  };

  block input{}, mask{};
  for ( usize i = 0; i < sizeof(V); ++i ) input.data[i] = static_cast<u8>(i + 1);
  const P src(__builtin_bit_cast(V, input));
  for ( usize k = 0; k < 256; ++k ) {
    for ( usize i = 0; i < sizeof(V); ++i ) mask.data[i] = static_cast<u8>(k + 13 * i);
    const auto packet = src.shuffle(P(__builtin_bit_cast(V, mask)));
    const block out = __builtin_bit_cast(block, static_cast<V>(packet));
    for ( usize i = 0; i < sizeof(V); ++i ) {
      const auto m = mask.data[i];
      if ( out.data[i] != ((m & 128) ? 0 : input.data[(i & ~usize(15)) + (m & 15)]) ) return false;
    }
  }
  return true;
}

int
main()
{
  if ( !shuffle_bytes<s::v8>() || !shuffle_bytes<s::vfloat>() ) return 6;
#if !defined(__micron_arch_arm32)
  if ( !shuffle_bytes<s::vdouble>() ) return 6;
#endif
#if defined(__micron_x86_avx)
  if ( !shuffle_bytes<s::wfloat>() || !shuffle_bytes<s::wdouble>() ) return 6;
#endif
#if defined(__micron_x86_avx2)
  if ( !shuffle_bytes<s::w8>() ) return 6;
#endif
  return 1;
}
