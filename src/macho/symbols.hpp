//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "linkedit.hpp"

namespace micron::macho::__impl
{

inline bool
relocations(image &img, u32 sec, u32 off, u32 count, limits &lim)
{
  if ( !count ) return true;
  if ( !img.bytes.table(off, count, 8) || !lim.take(count) ) return false;
  if ( img.relocations.empty() ) img.relocations.reserve(count);
  for ( u64 i = 0; i < count; ++i ) {
    const u32 a = img.bytes.d(off + i * 8), b = img.bytes.d(off + i * 8 + 4);
    relocation r{};
    r.section = sec;
    if ( (a >> 31) && img.hdr.cpu != 0x1000007 && img.hdr.cpu != 0x100000c ) {
      r.scattered = true;
      r.address = a & 0xffffff;
      r.value = b;
      r.type = (a >> 24) & 15;
      r.length = (a >> 28) & 3;
      r.pc_relative = (a >> 30) & 1;
    } else {
      r.address = a;
      const bool big = img.hdr.big;
      r.index = big ? b >> 8 : b & 0xffffff;
      r.type = big ? b & 15 : b >> 28;
      r.length = (b >> (big ? 5 : 25)) & 3;
      r.pc_relative = (b >> (big ? 7 : 24)) & 1;
      r.external = (b >> (big ? 4 : 27)) & 1;
      if ( r.external && r.index >= img.symbols.size() ) return false;
    }
    img.relocations.push_back(r);
  }
  return true;
}

inline bool
symbols(image &img, limits &lim)
{
  const auto t = img.symtab;
  const bool wide = img.hdr.wide;
  const u32 n = t.d(12), step = wide ? 16 : 12;
  if ( !lim.take(n) ) return false;
  if ( n ) img.symbols.reserve(n);
  const u64 base = t.d(8);
  for ( u64 i = 0; i < n; ++i ) {
    const auto v = img.bytes.part(base + step * i, step);
    symbol s{ {}, {}, v.word(8, wide), v.d(0), v.w(6), v.b(4), v.b(5) };
    if ( s.string_index ) {
      s.name = img.strings.string(s.string_index, lim);
      if ( !s.name.ptr ) return false;
    }
    if ( !s.stab() && (s.type & 14) == 10 ) {
      s.indirect_name = img.strings.string(s.value, lim);
      if ( !s.indirect_name.ptr ) return false;
    }
    if ( !s.stab() && (s.type & 14) == 14 && (!s.section || s.section > img.sections.size()) ) return false;
    img.symbols.push_back(s);
  }

  for ( u32 i = 0; i < img.sections.size(); ++i ) {
    const auto &s = img.sections[i];
    if ( !relocations(img, i + 1, s.reloc_offset, s.reloc_count, lim) ) return false;
  }
  const auto d = img.dysymtab;
  if ( !d.ptr ) return true;
  for ( u32 j = 8; j <= 24; j += 8 )
    if ( d.d(j) + static_cast<u64>(d.d(j + 4)) > n ) return false;
  if ( !relocations(img, 0, d.d(64), d.d(68), lim) || !relocations(img, 0, d.d(72), d.d(76), lim) ) return false;
  for ( u32 j = 32; j <= 56; j += 8 ) {
    const u32 count = d.d(j + 4), width = j == 32 ? 8 : j == 40 ? (wide ? 56 : 52) : 4;
    if ( !count ) continue;
    if ( !img.bytes.table(d.d(j), count, width) || !lim.take(count) ) return false;
    for ( u64 i = 0; i < count; ++i ) {
      const auto v = img.bytes.part(d.d(j) + width * i, width);
      const u32 x = v.d(0);
      if ( j == 32 ) {
        if ( x >= n || v.d(4) >= d.d(44) ) return false;
        img.toc.push_back(toc_entry{ x, v.d(4) });
      } else if ( j == 40 ) {
        const auto name = img.strings.string(x, lim);
        if ( !name.ptr ) return false;
        img.modules.push_back(module{ name, v.d(4), v.d(8), v.d(12), v.d(16), v.d(20), v.d(24), v.d(28), v.d(32), v.d(36), v.d(40),
                                      wide ? v.q(48) : v.d(44), wide ? v.d(44) : v.d(48) });
      } else if ( j == 48 ) {
        const reference r{ v.big ? x >> 8 : x & 0xffffff, v.big ? x & 255 : x >> 24 };
        if ( r.index >= n ) return false;
        img.references.push_back(r);
      } else {
        if ( !(x & 0xc0000000) && x >= n ) return false;
        img.indirect.push_back(x);
      }
    }
  }
  return true;
}

inline bool
signature(image &img, view v, limits &lim)
{
  v.big = true;
  const u32 length = v.d(4), count = v.d(8);
  if ( v.d(0) != 0xfade0cc0 && v.d(0) != 0xfade0cc1 && v.d(0) != 0xfade0b02 && v.d(0) != 0xfade0c01 ) return false;
  v = v.part(0, length);
  if ( !v.table(12, count, 8) || !lim.take(count) ) return false;
  for ( u64 i = 0; i < count; ++i ) {
    const u64 pos = v.d(16 + 8 * i);
    const auto blob_bytes = v.part(pos, v.d(pos + 4));
    if ( pos < 12 + 8ull * count || blob_bytes.len < 8 ) return false;
    img.signatures.push_back(blob{ v.d(12 + 8 * i), blob_bytes.d(0), blob_bytes });
  }
  return true;
}

inline bool
link_data(image &img, const command &cmd, limits &lim)
{
  const auto v = cmd.payload;
  if ( !v.len ) return true;
  switch ( cmd.code() ) {
  case 22:
    if ( !lim.take(v.len / 4) ) return false;
    for ( u64 i = 0; i < v.len; i += 4 ) {
      const u32 x = v.d(i);
      img.hints.push_back(reference{ v.big ? x & 0xffffff : x >> 8, v.big ? x >> 24 : x & 255 });
    }
    break;
  case 29:
  case 43:
    return signature(img, v, lim);
  case 30:
    return split_info(img, v, lim);
  case 46:
    return optimization_hints(img, v, lim);
  case 55:
    return function_variants(img, v, lim);
  case 56:
    return variant_fixups(img, v, lim);
  case 38: {
    u64 at = 0, addr = img.base, delta = 0;
    while ( at < v.len ) {
      if ( !v.leb(at, delta) ) return false;
      if ( !delta ) break;
      if ( !lim.take() || !object_file::add(addr, delta) || !object_file::extent(addr, 0, img.hdr.wide) ) return false;
      img.functions.push_back(addr);
    }
    break;
  }
  case 41:
    if ( v.len % 8 || !lim.take(v.len / 8) ) return false;
    for ( u64 i = 0; i < v.len; i += 8 ) {
      if ( !img.bytes.has(v.d(i), v.w(i + 4)) ) return false;
      img.data_in_code.push_back(data_entry{ v.d(i), v.w(i + 4), v.w(i + 6) });
    }
    break;
  }
  return true;
}

}      // namespace micron::macho::__impl
