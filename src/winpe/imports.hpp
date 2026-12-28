//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "image.hpp"

namespace micron::winpe::__impl
{

inline bool
exports(image &img, view dir, limits &lim)
{
  const auto base = img.directories[0].rva;
  const u32 first = dir.d(16), count = dir.d(20), n = dir.d(24);
  if ( dir.len < 40 || !lim.take(count) || !lim.take(n) || first + static_cast<u64>(count) > 0x100000000ull ) return false;
  const auto targets = img.at_rva(dir.d(28)), names = img.at_rva(dir.d(32)), ords = img.at_rva(dir.d(36));
  if ( (count && (!dir.d(28) || !targets.table(0, count, 4)))
       || (n && (!dir.d(32) || !dir.d(36) || !names.table(0, n, 4) || !ords.table(0, n, 2))) )
    return false;
  if ( dir.d(12) ) {
    img.dll_name = img.at_rva(dir.d(12)).string(0, lim);
    if ( !img.dll_name.ptr ) return false;
  }
  vector<u8> named{};
  if ( count ) named.resize(count, 0);
  const auto emit = [&](u32 idx, text name) {
    const u32 rva = targets.d(4ull * idx);
    if ( !rva ) return true;
    text forward{};
    if ( rva >= base && rva - base < dir.len ) {
      forward = dir.string(rva - base, lim);
      if ( !forward.ptr ) return false;
    }
    img.exports.push_back(export_entry{ name, forward, first + idx, rva });
    return true;
  };
  for ( u64 i = 0; i < n; ++i ) {
    const u32 idx = ords.w(i * 2), rva = names.d(i * 4);
    if ( idx >= count || !rva ) return false;
    const auto name = img.at_rva(rva).string(0, lim);
    if ( !name.ptr || !emit(idx, name) ) return false;
    named[idx] = 1;
  }
  for ( u32 j = 0; j < count; ++j )
    if ( !named[j] && !emit(j, {}) ) return false;
  return true;
}

inline bool
imports(image &img, view dir, bool delay, limits &lim)
{
  const bool wide = img.hdr.wide;
  const u64 step = delay ? 32 : 20, w = wide ? 8 : 4, mask = 1ull << (8 * w - 1);
  for ( u64 at = 0; dir.has(at, step); at += step ) {
    const auto v = dir.part(at, step);
    if ( !v.q(0) && !v.q(8) && !v.d(16) && (!delay || (!v.d(20) && !v.q(24))) ) return true;
    if ( !lim.take() ) return false;
    const bool va = delay && !(v.d(0) & 1);
    const auto rva = [&](u32 off) -> u32 {
      const auto x = v.d(off);
      return !va || !x ? x : x >= img.opt.image_base ? x - img.opt.image_base : ~0u;
    };
    const u32 name = rva(delay ? 4 : 12), iat = rva(delay ? 12 : 16), lookup = rva(delay ? 16 : 0);
    if ( !name || !iat ) return false;
    const auto library = img.at_rva(name).string(0, lim);
    if ( !library.len ) return false;
    img.libraries.push_back(import_descriptor{ library, lookup, iat, v.d(delay ? 28 : 4), delay ? 0 : v.d(8), delay ? v.d(0) : 0,
                                               delay ? rva(8) : 0, delay ? rva(20) : 0, delay ? rva(24) : 0, delay });
    const auto entries = img.at_rva(lookup ? lookup : iat);
    for ( u64 j = 0;; j += w ) {
      if ( !entries.has(j, w) ) return false;
      const auto value = entries.word(j, wide);
      if ( !value ) break;
      if ( !lim.take() || iat + j + w > 0x100000000ull ) return false;
      import_entry row{ library, {}, static_cast<u32>(iat + j), static_cast<u16>(value), (value & mask) != 0, delay };
      if ( !row.ordinal ) {
        const auto hint = va ? img.at_va(value) : img.at_rva(value);
        row.hint_or_ordinal = hint.w(0);
        row.name = hint.string(2, lim);
        if ( !row.name.ptr ) return false;
      }
      img.imports.push_back(row);
    }
  }
  return false;
}

inline bool
bound(image &img, view dir, limits &lim)
{
  u32 remaining = 0;
  for ( u64 at = 0; dir.has(at, 8); at += 8 ) {
    if ( !dir.q(at) ) return !remaining;
    const auto name = dir.string(dir.w(at + 4), lim);
    if ( !name.len || !lim.take() ) return false;
    img.bound.push_back(bound_import{ name, dir.d(at), dir.w(at + 6), remaining != 0 });
    if ( remaining )
      --remaining;
    else
      remaining = dir.w(at + 6);
  }
  return false;
}

}      // namespace micron::winpe::__impl
