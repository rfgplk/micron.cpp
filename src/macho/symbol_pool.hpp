//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "image.hpp"

namespace micron::macho::__impl
{
struct bit_reader {
  view data;
  u64 pos = 16;
  bool valid = true;

  u32
  get(u32 n)
  {
    const auto at = pos >> 3;
    const auto shift = pos & 7;
    pos += n;
    if ( (pos + 7) / 8 > data.len ) {
      valid = false;
      return 0;
    }
    const u32 word = data.b(at) | (data.b(at + 1) << 8) | (data.b(at + 2) << 16);
    return (word >> shift) & ((1u << n) - 1);
  }
};

struct codes {
  micron::array<u16, 16> count{};
  micron::array<u16, 288> values{};

  bool
  build(const u8 *length, u32 n, bool strict = false)
  {
    micron::array<u16, 16> offset{};
    for ( u32 j = 0; j < n; ++j ) ++count[length[j]];
    i32 free = 1;
    for ( u32 k = 1; k <= 15; ++k ) {
      free = 2 * free - count[k];
      if ( free < 0 ) return false;
      if ( k > 1 ) offset[k] = offset[k - 1] + count[k - 1];
    }
    if ( free && (strict || count[0] + count[1] != n) ) return false;
    for ( u32 j = 0; j < n; ++j )
      if ( length[j] ) values[offset[length[j]]++] = j;
    return true;
  }

  u32
  read(bit_reader &in) const
  {
    u32 first = 0, base = 0, value = 0;
    for ( u32 k = 1; k <= 15; ++k ) {
      value = 2 * value + in.get(1);
      if ( value - first < count[k] ) return values[base + value - first];
      first = 2 * (first + count[k]);
      base += count[k];
    }
    in.valid = false;
    return ~0u;
  }
};

inline bool
codebooks(bit_reader &in, codes &lit, codes &dist, bool fixed)
{
  micron::array<u8, 320> lengths{};
  if ( fixed ) {
    for ( u32 i = 0; i < 320; ++i ) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : i < 288 ? 8 : 5;
    return lit.build(lengths.data(), 288) && dist.build(lengths.data() + 288, 32);
  }
  const u32 nl = in.get(5) + 257;
  const u32 nd = in.get(5) + 1;
  const u32 nc = in.get(4) + 4;
  if ( nl > 286 ) return false;
  const micron::array<u8, 19> order{ 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
  micron::array<u8, 19> alphabet{};
  for ( u32 i = 0; i < nc; ++i ) alphabet[order[i]] = in.get(3);
  codes tree{};
  if ( !tree.build(alphabet.data(), 19, true) ) return false;
  for ( u32 i = 0; i < nl + nd; ) {
    const u32 sym = tree.read(in);
    if ( !in.valid || (sym == 16 && !i) ) return false;
    const u32 reps = sym < 16 ? 1 : sym == 16 ? 3 + in.get(2) : sym == 17 ? 3 + in.get(3) : 11 + in.get(7);
    if ( reps > nl + nd - i ) return false;
    const u8 value = sym < 16 ? sym : sym == 16 ? lengths[i - 1] : 0;
    for ( u32 j = 0; j < reps; ++j ) lengths[i++] = value;
  }
  return lengths[256] && lit.build(lengths.data(), nl) && dist.build(lengths.data() + nl, nd);
}

inline bool
inflate_pool(view pool, vector<u8> &out, limits &lim)
{
  pool.big = false;
  if ( pool.len < 8 || (pool.b(0) & 15) != 8 || pool.b(0) > 0x78 || (pool.b(1) & 32) || ((pool.b(0) << 8) + pool.b(1)) % 31 ) return false;
  bit_reader in{ pool };
  const u32 window = 256u << (pool.b(0) >> 4);
  const u64 cap = lim.strings < 0x3ffffff ? lim.strings : 0x3ffffff;
  bool final = false;
  while ( !final ) {
    if ( !lim.work() ) return false;
    final = in.get(1);
    const auto type = in.get(2);
    if ( type == 3 || !in.valid ) return false;
    if ( !type ) {
      in.pos = (in.pos + 7) & ~7ull;
      const auto n = in.get(16);
      if ( (in.get(16) ^ n) != 65535 || !in.valid || !pool.has(in.pos / 8, n) || !lim.work(n) || out.size() + n > cap ) return false;
      for ( u32 j = 0; j < n; ++j ) out.push_back(pool.b(in.pos / 8 + j));
      in.pos += 8 * n;
      continue;
    }
    codes lit{}, dist{};
    if ( !codebooks(in, lit, dist, type == 1) ) return false;
    for ( ;; ) {
      const auto code = lit.read(in);
      if ( !in.valid || code > 285 ) return false;
      if ( code == 256 ) break;
      if ( code < 256 ) {
        if ( out.size() == cap || !lim.work() ) return false;
        out.push_back(static_cast<u8>(code));
        continue;
      }
      const u32 k = code - 257;
      const u32 le = k < 8 ? 0 : k / 4 - 1;
      const u32 len = k < 8 ? k + 3 : k == 28 ? 258 : 3 + ((4 + (k & 3)) << le) + in.get(le);
      const u32 d = dist.read(in);
      if ( !in.valid || d > 29 ) return false;
      const u32 de = d < 4 ? 0 : d / 2 - 1;
      const u32 back = d < 4 ? d + 1 : 1 + ((2 + (d & 1)) << de) + in.get(de);
      if ( !in.valid || back > window || back > out.size() || out.size() + len > cap || !lim.work(len) ) return false;
      for ( u32 j = 0; j < len; ++j ) {
        const auto b = out[out.size() - back];
        out.push_back(b);
      }
    }
  }
  u32 a = 1, b = 0;
  for ( const auto byte : out ) {
    a = (a + byte) % 65521;
    b = (b + a) % 65521;
  }
  pool.big = true;
  const u64 end = (in.pos + 7) / 8;
  return pool.has(end, 4) && pool.d(end) == ((b << 16) | a);
}
}      // namespace micron::macho::__impl
