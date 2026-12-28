//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "image.hpp"
#include "symbol_pool.hpp"

namespace micron::macho::__impl
{

inline bool
walk_chain(image &img, const segment &s, u64 page, u32 start, u16 size, u16 fmt, u32 max_pointer, limits &lim)
{
  const bool small = fmt >= 3 && fmt <= 5;
  const u32 stride = fmt == 1 || fmt == 9 || fmt == 12 || fmt == 13 ? 8 : fmt == 11 ? 1 : 4;
  const u32 width = small ? 4 : 8;
  u64 pos = start;
  for ( ;; ) {
    const u64 relative = page + pos;
    if ( relative < s.file_address() - s.address ) return false;
    const u64 off = relative - (s.file_address() - s.address);
    if ( pos + width > size || off > s.stored || width > s.stored - off || relative > s.size || width > s.size - relative || !lim.take() )
      return false;
    const u64 x = img.bytes.word(s.offset + off, !small);
    fixup f{};
    f.raw = x;
    f.address = s.address + relative;
    f.format = fmt;
    u32 delta = (x >> 51) & 0xfff;
    if ( fmt == 2 || fmt == 6 ) {
      f.bind = x >> 63;
      if ( f.bind ) {
        f.ordinal = x & 0xffffff;
        f.addend = (x >> 24) & 255;
      } else {
        f.target = x & 0xfffffffffull;
        if ( fmt == 6 && !object_file::add(f.target, img.base) ) return false;
        f.target |= ((x >> 36) & 255) << 56;
      }
    } else if ( small ) {
      delta = fmt == 4 ? x >> 30 : fmt == 5 ? x >> 26 : (x >> 26) & 31;
      f.bind = fmt == 3 && (x >> 31);
      if ( f.bind ) {
        f.ordinal = x & 0xfffff;
        f.addend = (x >> 20) & 63;
      } else {
        f.target = x & (fmt == 4 ? 0x3fffffff : 0x3ffffff);
        if ( fmt == 3 && max_pointer && f.target > max_pointer ) f.target = static_cast<u32>(f.target - ((0x4000000ull + max_pointer) / 2));
      }
    } else if ( fmt == 8 || fmt == 11 ) {
      f.target = x & 0x3fffffff;
      f.authenticated = x >> 63;
    } else if ( fmt == 14 ) {
      const auto index = (x >> 28) & 15;
      if ( index >= img.segments.size() ) return false;
      f.target = img.segments[index].address;
      if ( !object_file::add(f.target, x & 0xfffffff) ) return false;
      f.authenticated = x >> 63;
    } else if ( fmt == 13 ) {
      f.authenticated = x >> 63;
      f.target = x & 0x3ffffffff;
      if ( !f.authenticated ) f.target |= ((x >> 34) & 255) << 56;
      delta = (x >> 52) & 2047;
    } else {
      delta &= 2047;
      f.authenticated = x >> 63;
      f.bind = (x >> 62) & 1;
      if ( f.bind ) {
        f.ordinal = x & (fmt == 12 ? 0xffffff : 0xffff);
        if ( !f.authenticated ) f.addend = static_cast<i64>(x << 13) >> 45;
      } else {
        f.target = x & (f.authenticated ? 0xffffffffull : 0x7ffffffffffull);
        if ( (f.authenticated || (fmt != 1 && fmt != 10)) && !object_file::add(f.target, img.base) ) return false;
        if ( !f.authenticated ) f.target |= ((x >> 43) & 255) << 56;
      }
    }
    if ( f.bind && f.ordinal >= img.imports.size() ) return false;
    img.fixups.push_back(f);
    if ( !delta ) return true;
    pos += delta * stride;
  }
}

inline const char *
chains(image &img, view v, limits &lim)
{
  constexpr const char *bad = "invalid Mach-O chained fixups";
  if ( v.len < 28 || v.d(0) != 0 ) return bad;
  const u32 n = v.d(16), fmt = v.d(20), width = fmt == 1 ? 4 : fmt == 2 ? 8 : 16;
  if ( v.d(24) > 1 ) return "unknown Mach-O symbol pool format";
  if ( n && (!fmt || fmt > 3 || !v.table(v.d(8), n, width) || !lim.take(n)) ) return bad;
  auto pool = v.tail(v.d(12));
  if ( n && v.d(24) == 1 ) {
    vector<u8> decoded{};
    if ( !inflate_pool(pool, decoded, lim) ) return "invalid compressed Mach-O chained symbol pool";
    img.symbol_pool = micron::move(decoded);
    pool = { img.symbol_pool->data(), img.symbol_pool->size() };
  }
  for ( u64 i = 0; i < n; ++i ) {
    const auto rec = v.part(v.d(8) + width * i, width);
    const u32 sign = fmt == 3 ? 65536 : 256;
    const i32 ord = rec.d(0) & (sign - 1);
    const auto name = pool.string(fmt == 3 ? rec.d(4) : rec.d(0) >> 9, lim);
    if ( !name.ptr ) return bad;
    const i64 addend = fmt == 3 ? static_cast<i64>(rec.q(8)) : static_cast<i32>(rec.d(4));
    img.imports.push_back(
        chain_import{ name, ord > static_cast<i32>(sign) - 16 ? ord - static_cast<i32>(sign) : ord, addend, (rec.d(0) & sign) != 0 });
  }
  const auto starts = v.tail(v.d(4));
  const u32 count = starts.d(0);
  if ( !starts.table(4, count, 4) || count > img.segments.size() ) return bad;
  for ( u64 i = 0; i < count; ++i ) {
    const u32 pos = starts.d(4 + 4 * i);
    if ( !pos ) continue;
    const auto info = starts.part(pos, starts.d(pos));
    const u16 size = info.w(4), kind = info.w(6), pages = info.w(20);
    if ( (size != 4096 && size != 16384) || !kind || kind > 14 || !info.table(22, pages, 2) || !lim.work(pages) ) return bad;
    const auto &s = img.segments[i];
    if ( s.address < img.base || s.address - img.base != info.q(8) ) return bad;
    for ( u64 j = 0; j < pages; ++j ) {
      u16 start = info.w(22 + 2 * j);
      if ( start == 65535 ) continue;
      const bool multi = start & 0x8000;
      u32 index = start & 32767;
      do {
        if ( multi ) {
          if ( index < pages || !info.has(22 + index * 2ull, 2) ) return bad;
          start = info.w(22 + index++ * 2ull);
        }
        if ( !walk_chain(img, s, j * size, start & 32767, size, kind, info.d(16), lim) ) return bad;
      } while ( multi && !(start & 0x8000) );
    }
  }
  return nullptr;
}

}      // namespace micron::macho::__impl
