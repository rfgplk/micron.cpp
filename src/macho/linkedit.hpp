//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "image.hpp"

namespace micron::macho::__impl
{

inline bool
optimization_hints(image &img, view v, limits &lim)
{
  u64 at = 0, kind, count, arg;
  while ( at < v.len ) {
    if ( !v.leb(at, kind) ) return false;
    if ( !kind ) break;
    if ( !v.leb(at, count) || count > v.len - at || !lim.take() || !lim.take(count) ) return false;
    img.optimizations.push_back(optimization_hint{ kind, img.hint_arguments.size(), static_cast<usize>(count) });
    for ( u64 i = 0; i < count; ++i ) {
      if ( !v.leb(at, arg) ) return false;
      img.hint_arguments.push_back(arg);
    }
  }
  return true;
}

inline bool
split_info(image &img, view v, limits &lim)
{
  u64 at = 0, delta;
  if ( v.b(0) != 0x7f ) {
    while ( at < v.len ) {
      const auto kind = v.b(at++);
      if ( !kind ) return true;
      u64 offset = 0;
      for ( ;; ) {
        if ( !v.leb(at, delta) ) return false;
        if ( !delta ) break;
        if ( !lim.take() || !object_file::add(offset, delta) ) return false;
        img.split_references.push_back(split_reference{ offset, 0, kind, 0, 0, true });
      }
    }
    return false;
  }
  at = 1;
  u64 pairs, from, to, targets, groups, kind, count;
  if ( !v.leb(at, pairs) || !lim.work(pairs) ) return false;
  for ( u64 i = 0; i < pairs; ++i ) {
    if ( !v.leb(at, from) || !v.leb(at, to) || from > 0xffffffff || to > 0xffffffff || !v.leb(at, targets) || !lim.work(targets) )
      return false;
    u64 dst = 0;
    for ( u64 j = 0; j < targets; ++j ) {
      if ( !v.leb(at, delta) || !object_file::add(dst, delta) || !v.leb(at, groups) || !lim.work(groups) ) return false;
      for ( u64 k = 0; k < groups; ++k ) {
        if ( !v.leb(at, kind) || !v.leb(at, count) || !lim.take(count) ) return false;
        u64 src = 0;
        for ( u64 l = 0; l < count; ++l ) {
          if ( !v.leb(at, delta) || !object_file::add(src, delta) ) return false;
          img.split_references.push_back(split_reference{ src, dst, kind, static_cast<u32>(from), static_cast<u32>(to), false });
        }
      }
    }
  }
  return true;
}

inline bool
function_variants(image &img, view v, limits &lim)
{
  const u64 tables = v.d(0);
  if ( !v.table(4, tables, 4) || !lim.take(tables) ) return false;
  u64 end = 4 + tables * 4;
  for ( u32 i = 0; i < tables; ++i ) {
    const u64 off = v.d(4 + 4ull * i);
    const auto t = v.tail(off);
    const u64 n = t.d(4);
    if ( off < end || !t.table(8, n, 8) || !lim.take(n) ) return false;
    end = off + 8 + n * 8;
    for ( u64 j = 0; j < n; ++j ) {
      const u32 word = t.d(8 + j * 8), target = t.big ? word >> 1 : word & 0x7fffffff;
      const bool nested = t.big ? word & 1 : word >> 31;
      if ( nested && target >= tables ) return false;
      img.variants.push_back(function_variant{ i, t.d(0), target, nested, t.part(12 + j * 8, 4) });
    }
  }
  return true;
}

inline bool
variant_fixups(image &img, view v, limits &lim)
{
  if ( v.len % 8 || !lim.take(v.len / 8) ) return false;
  for ( u64 i = 0; i < v.len; i += 8 ) {
    const u32 word = v.d(i + 4);
    const auto bits = [&](u32 at, u32 width) { return (word >> (v.big ? 32 - at - width : at)) & ((1u << width) - 1); };
    img.variant_fixups.push_back(
        variant_fixup{ v.d(i), bits(0, 4), bits(4, 8), bits(14, 2), bits(16, 16), bits(12, 1) != 0, bits(13, 1) != 0 });
  }
  return true;
}

}      // namespace micron::macho::__impl
