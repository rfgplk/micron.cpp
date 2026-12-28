//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "extra.hpp"
#include "imports.hpp"

namespace micron::winpe::__impl
{

inline bool
resources(image &img, view dir, limits &lim)
{
  struct task {
    u32 parent, at, depth;
  };

  vector<task> todo{};
  todo.push_back(task{ ~0u, 0, 0 });
  while ( !todo.empty() ) {
    const auto node = todo.back();
    todo.pop_back();
    const auto v = dir.tail(node.at);
    const u32 n = v.w(12) + v.w(14);
    if ( node.depth > 64 || !v.table(16, n, 8) || !lim.take(n) ) return false;
    for ( u32 j = 0; j < n; ++j ) {
      const u32 key = v.d(16 + j * 8), value = v.d(20 + j * 8), at = value & 0x7fffffff;
      resource row{};
      row.parent = node.parent;
      row.id = key;
      if ( key >> 31 ) {
        const u32 pos = key & 0x7fffffff;
        row.name = dir.part(pos + 2, 2ull * dir.w(pos));
        if ( !row.name.ptr || row.name.len > lim.strings ) return false;
        lim.strings -= row.name.len;
      }
      if ( !dir.has(at, 16) ) return false;
      row.directory = value >> 31;
      if ( row.directory ) {
        todo.push_back(task{ static_cast<u32>(img.resources.size()), at, node.depth + 1 });
        row.data = dir.part(at, 16);
      } else {
        row.rva = dir.d(at);
        row.size = dir.d(at + 4);
        row.codepage = dir.d(at + 8);
        row.reserved = dir.d(at + 12);
        row.data = img.at_rva(row.rva).part(0, row.size);
        if ( row.size && !row.data.ptr ) return false;
      }
      img.resources.push_back(row);
    }
  }
  return true;
}

inline bool
certificates(image &img, view dir, limits &lim)
{
  if ( img.directories[4].rva % 8 ) return false;
  for ( u64 at = 0; at < dir.len; ) {
    const u64 len = dir.d(at), pad = (len + 7) & ~7ull;
    if ( len < 8 || !dir.has(at, pad) || !lim.take() ) return false;
    img.certificates.push_back(certificate{ dir.w(at + 4), dir.w(at + 6), dir.part(at + 8, len - 8) });
    at += pad;
  }
  return true;
}

inline bool
relocations(image &img, view dir, limits &lim)
{
  for ( u64 at = 0; at < dir.len; ) {
    const u32 page = dir.d(at), size = dir.d(at + 4);
    if ( size < 8 || size % 2 || !dir.has(at, size) || !lim.work() || !lim.take((size - 8) / 2) ) return false;
    const auto entries = dir.part(at + 8, size - 8);
    for ( u64 j = 0; j < entries.len; j += 2 ) {
      const u16 word = entries.w(j), kind = word >> 12;
      if ( !kind ) continue;
      if ( page + static_cast<u64>(word & 4095) > 0xffffffff ) return false;
      base_relocation r{ page + (word & 4095u), kind, 0 };
      if ( kind == 4 ) {
        j += 2;
        if ( !entries.has(j, 2) ) return false;
        r.adjustment = entries.w(j);
      }
      img.bases.push_back(r);
    }
    at += size;
  }
  return true;
}

inline bool
debug(image &img, view dir, limits &lim)
{
  if ( dir.len % 28 || !lim.take(dir.len / 28) ) return false;
  for ( u64 at = 0; at < dir.len; at += 28 ) {
    const auto v = dir.part(at, 28);
    const u32 n = v.d(16);
    debug_entry d{ v.d(0), v.d(4), v.w(8), v.w(10), v.d(12), v.d(20), v.d(24), {}, {}, 0, {} };
    d.bytes = d.offset ? img.bytes.part(d.offset, n) : img.at_rva(d.rva).part(0, n);
    if ( n && !d.bytes.ptr ) return false;
    if ( d.type == 2 && (d.bytes.d(0) == 0x53445352 || d.bytes.d(0) == 0x3031424e) ) {
      const bool rsds = d.bytes.d(0) == 0x53445352;
      if ( rsds ) d.guid = d.bytes.part(4, 16);
      d.age = d.bytes.d(rsds ? 20 : 12);
      d.path = d.bytes.string(rsds ? 24 : 16, lim);
      if ( !d.path.ptr ) return false;
    }
    if ( d.type == 3 && !frames(img, d.bytes, lim) ) return false;
    img.debug.push_back(d);
  }
  return true;
}

inline bool
tls(image &img, view v, limits &lim)
{
  const bool wide = img.hdr.wide;
  const u32 w = wide ? 8 : 4;
  if ( v.len < 4 * w + 8 ) return false;
  img.tls = { v.word(0, wide), v.word(w, wide), v.word(2 * w, wide), v.word(3 * w, wide), v.d(4 * w), v.d(4 * w + 4) };
  if ( img.tls.end < img.tls.start ) return false;
  if ( !img.tls.callbacks ) return true;
  const auto entries = img.at_va(img.tls.callbacks);
  for ( u64 at = 0; entries.has(at, w); at += w ) {
    const u64 va = entries.word(at, wide);
    if ( !va ) return true;
    if ( !lim.take() ) return false;
    img.callbacks.push_back(va);
  }
  return false;
}

inline bool
load_configuration(image &img, view dir)
{
  if ( dir.len < 4 ) return false;
  const auto v = dir.d(0) && dir.d(0) < dir.len ? dir.part(0, dir.d(0)) : dir;
  const bool wide = img.hdr.wide;
  const auto field = [&](u32 x, u32 y) { return v.word(wide ? y : x, wide); };
  img.config = { v,
                 v.d(0),
                 v.d(4),
                 v.w(8),
                 v.w(10),
                 v.d(12),
                 v.d(16),
                 v.d(20),
                 field(24, 24),
                 field(28, 32),
                 field(32, 40),
                 field(36, 48),
                 field(40, 56),
                 field(48, 64),
                 v.d(wide ? 72 : 44),
                 v.w(wide ? 76 : 52),
                 v.w(wide ? 78 : 54),
                 field(56, 80),
                 field(60, 88),
                 field(64, 96),
                 field(68, 104),
                 field(72, 112),
                 field(76, 120),
                 field(80, 128),
                 field(84, 136),
                 v.d(wide ? 144 : 88),
                 v.part(wide ? 148 : 92, 12),
                 field(104, 160),
                 field(108, 168),
                 field(112, 176),
                 field(116, 184) };
  return v.len >= 4;
}

inline bool
managed(image &img, view v)
{
  if ( v.d(0) < 72 || v.d(0) > v.len ) return false;
  const auto at = [&](u32 i) { return directory{ v.d(i), v.d(i + 4) }; };
  img.clr = { v.d(0), v.w(4), v.w(6), at(8), v.d(16), v.d(20), at(24), at(32), at(40), at(48), at(56), at(64) };
  for ( u32 i = 8; i < 72; i += 8 )
    if ( i != 16 && v.d(i + 4) && !img.at_rva(v.d(i)).has(0, v.d(i + 4)) ) return false;
  return true;
}

inline bool
read_directory(image &img, u32 index, view v, limits &lim)
{
  const u16 m = img.hdr.machine;
  switch ( index ) {
  case 0:
    return exports(img, v, lim);
  case 1:
  case 13:
    return imports(img, v, index == 13, lim);
  case 2:
    return resources(img, v, lim);
  case 3: {
    const bool mips = (m >= 0x160 && m <= 0x169) || m == 0x266 || m == 0x366 || m == 0x466;
    const u32 w = m == 0x8664 || m == 0x200 ? 12 : mips ? 20 : 8;
    if ( v.len % w || !lim.take(v.len / w) ) return false;
    for ( u64 i = 0; i < v.len; i += w ) {
      const auto row = v.part(i, w);
      img.exceptions.push_back(runtime_function{ row.d(0), w == 8 ? 0 : row.d(4), row.d(w == 8 ? 4 : 8), row.d(12), row.d(16) });
    }
    return true;
  }
  case 4:
    return certificates(img, v, lim);
  case 5:
    return relocations(img, v, lim);
  case 6:
    return debug(img, v, lim);
  case 9:
    return tls(img, v, lim);
  case 10:
    return load_configuration(img, v);
  case 11:
    return bound(img, v, lim);
  case 12: {
    const u32 step = img.hdr.wide ? 8 : 4;
    if ( v.len % step || !lim.take(v.len / step) ) return false;
    for ( u64 i = 0; i < v.len; i += step ) img.iat.push_back(v.word(i, img.hdr.wide));
    return true;
  }
  case 14:
    return managed(img, v);
  default:
    return true;
  }
}

}      // namespace micron::winpe::__impl
