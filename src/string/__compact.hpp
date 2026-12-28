//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../memory/memory.hpp"
#include "../simd/strings.hpp"
#include "unitypes.hpp"

#if ( defined(__micron_x86_ssse3) || defined(__micron_arm_neon) ) && !defined(__micron_simd_generic) && !defined(MICRON_NO_SIMD)
#include "../simd/aliases.hpp"
#endif

namespace micron::__impl
{
#if ( defined(__micron_x86_ssse3) || defined(__micron_arm_neon) ) && !defined(__micron_simd_generic) && !defined(MICRON_NO_SIMD)
// NOTE: each half has eight input bytes so the shuffle needs only two small lookups
struct __pack_table {
  struct half {
    byte lane[8];
  };

  half low[256]{}, high[256]{};
  byte count[256]{};

  constexpr __pack_table()
  {
    for ( usize mask = 0; mask < 256; ++mask ) {
      for ( byte i = 0; i < 8; ++i ) {
        if ( mask & (1u << i) ) continue;
        low[mask].lane[count[mask]] = i;
        high[mask].lane[count[mask]++] = i + 8;
      }
    }
  }
};

inline constexpr __pack_table __pack_bytes{};

template<bool Pair, bool Replace>
inline void
__filter_blocks(byte *data, usize length, usize &read, usize &write, byte first, byte last, byte replacement)
{
  struct block {
    __pack_table::half lo, hi;
  };
#if defined(__micron_x86_ssse3)
  namespace lane = micron::simd::sse;
  const auto load = [](const byte *p) { return lane::loadu_i128(reinterpret_cast<const micron::simd::i128 *>(p)); };
  const auto a = lane::splat_i8(static_cast<char>(first)), b = lane::splat_i8(static_cast<char>(last));
  const auto delta = lane::splat_i8(static_cast<char>(first ^ replacement));
#else
  namespace lane = micron::simd::neon;
  const auto load = lane::load_u8;
  const auto a = lane::splat_u8(first), b = lane::splat_u8(last), delta = lane::splat_u8(first ^ replacement);
#endif
  while ( length - read >= 16 + Pair ) {
    auto v = load(data + read);
#if defined(__micron_x86_ssse3)
    auto matches = lane::eq_i8(v, a);
    if constexpr ( Pair ) matches = lane::and_i128(matches, lane::eq_i8(load(data + read + 1), b));
    u32 hits = lane::movemask_i8(matches);
    if constexpr ( Replace ) v = lane::xor_i128(v, lane::and_i128(matches, delta));
#else
    auto matches = lane::ceq_u8(v, a);
    if constexpr ( Pair ) matches = lane::and_u8(matches, lane::ceq_u8(load(data + read + 1), b));
    u32 hits = lane::movemask_u8(matches);
    if constexpr ( Replace ) v = lane::eor_u8(v, lane::and_u8(matches, delta));
#endif
    if constexpr ( Pair ) {
      // NOTE: a skipped overlapping start belongs to the preceding match and is discarded
      if ( hits & (hits << 1) ) {
        u32 pending = hits;
        hits = 0;
        while ( pending ) {
          const u32 bit = pending & (0u - pending);
          hits |= bit;
          pending &= ~(bit | (bit << 1));
        }
      }
    }
    const u32 drop = Pair ? (hits << 1) | (Replace ? 0u : hits) : hits;
    const u32 lo = drop & 255u, hi = (drop >> 8) & 255u;
    const block indices{ __pack_bytes.low[lo], __pack_bytes.high[hi] };
    const auto control = __builtin_bit_cast(decltype(v), indices);
#if defined(__micron_x86_ssse3)
    const auto packed = lane::shuffle_v_i8(v, control);
#else
    const auto packed = lane::tbl1_u8(v, control);
#endif
    const auto out = __builtin_bit_cast(block, packed);
    micron::memcpy(data + write, out.lo.lane, 8);
    write += __pack_bytes.count[lo];
    micron::memcpy(data + write, out.hi.lane, 8);
    write += __pack_bytes.count[hi];
    // NOTE: a pair starting in the final lane consumes the next byte too
    read += 16 + (drop >> 16);
  }
}
#endif

template<typename T>
inline usize
__filter_dense(T *data, usize length, usize write, usize match, usize n, const T *with, usize k)
{
  usize read = match + n;
  const T first = data[match], last = data[read - 1];
  if ( k ) data[write++] = *with;
#if ( defined(__micron_x86_ssse3) || defined(__micron_arm_neon) ) && !defined(__micron_simd_generic) && !defined(MICRON_NO_SIMD)
  if constexpr ( sizeof(T) == 1 ) {
    auto *p = reinterpret_cast<byte *>(data);
    if ( n == 1 )
      __filter_blocks<false, false>(p, length, read, write, first, first, 0);
    else if ( k )
      __filter_blocks<true, true>(p, length, read, write, first, last, *with);
    else
      __filter_blocks<true, false>(p, length, read, write, first, last, 0);
  }
#endif
  if ( n == 1 ) {
    for ( ; read < length; ++read ) {
      const T c = data[read];
      data[write] = c;
      write += c != first;
    }
  } else {
    while ( read < length ) {
      if ( data[read] == first && read + 1 < length && data[read + 1] == last ) {
        if ( k ) data[write++] = *with;
        read += 2;
      } else {
        data[write++] = data[read++];
      }
    }
  }
  return write;
}

// NOTE: consume nonoverlapping matches and move each surviving range at most once
template<typename S, typename F>
inline S &
__compact_string(S &s, const F *needle, usize n, const typename S::value_type *with = nullptr, usize k = 0)
{
  using T = typename S::value_type;
  const usize length = s.size();
  usize match = __string_find(s, needle, n);
  if ( match == npos ) return s;
  T *data = s.data();
  usize write = match;
  do {
    // NOTE: the current match remains intact until the next search finishes
    const usize read = match + n;
    const usize next = s.find_substr(data + match, n, read);
    if ( n <= 2 && k < n && next != npos && next - read < 16 ) {
      write = __filter_dense(data, length, write, match, n, with, k);
      break;
    }
    const usize keep = (next == npos ? length : next) - read;
    if ( k ) {
      micron::memcpy(data + write, with, k);
      write += k;
    }
    if ( keep && write != read ) micron::memmove(data + write, data + read, keep);
    write += keep;
    match = next;
  } while ( match != npos );
  if ( write < length ) micron::typeset<T>(data + write, T{}, length - write);
  s._buf_set_length(write);
  return s;
}
}
