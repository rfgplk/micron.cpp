//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "extra.hpp"

namespace micron::winpe::__impl
{

inline bool
optional(image &img, view v, limits &lim)
{
  const bool wide = v.w(0) == 0x20b;
  if ( !wide && v.w(0) != 0x10b ) return false;
  img.hdr.wide = wide;
  const u32 w = wide ? 8 : 4, p = 72 + 4 * w;
  if ( !v.table(p + 8, v.d(p + 4), 8) || !lim.take(v.d(p + 4)) ) return false;
  img.opt = { v.w(0),
              v.b(2),
              v.b(3),
              v.d(4),
              v.d(8),
              v.d(12),
              v.d(16),
              v.d(20),
              wide ? 0 : v.d(24),
              v.word(wide ? 24 : 28, wide),
              v.d(32),
              v.d(36),
              v.w(40),
              v.w(42),
              v.w(44),
              v.w(46),
              v.w(48),
              v.w(50),
              v.d(52),
              v.d(56),
              v.d(60),
              v.d(64),
              v.w(68),
              v.w(70),
              v.word(72, wide),
              v.word(72 + w, wide),
              v.word(72 + 2 * w, wide),
              v.word(72 + 3 * w, wide),
              v.d(p),
              v.d(p + 4) };
  const auto &h = img.opt;
  if ( !object_file::extent(h.image_base, h.image_size, wide) || !object_file::extent(h.image_base, h.entry, wide)
       || h.headers_size > img.bytes.len || h.headers_size < img.hdr.section_offset + 40ull * img.hdr.section_count )
    return false;
  for ( u32 j = 0; j < h.directory_count; ++j ) img.directories.push_back(directory{ v.d(p + 8 + j * 8), v.d(p + 12 + j * 8) });
  return true;
}

inline bool
read_import(image &img, limits &lim)
{
  const auto v = img.bytes;
  const auto names = v.part(20, v.d(12));
  auto &i = img.imported;
  i.type = v.w(18) & 3;
  i.name_type = (v.w(18) >> 2) & 7;
  i.hint_or_ordinal = v.w(16);
  if ( v.w(4) || i.type > 2 || i.name_type > 4 || (v.w(18) >> 5) ) return false;
  i.name = names.string(0, lim);
  i.library = names.string(i.name.len + 1, lim);
  if ( i.name_type == 4 ) i.export_as = names.string(i.name.len + i.library.len + 2, lim);
  return i.name.len && i.library.len && (i.name_type != 4 || i.export_as.len);
}

inline bool
symbols(image &img, limits &lim)
{
  const auto &h = img.hdr;
  const bool big = h.kind == format::bigobj;
  const u32 width = big ? 20 : 18, p = big ? 16 : 14;
  const u64 num = h.symbol_count;
  if ( !h.symbol_offset ) return !num;
  if ( !img.bytes.table(h.symbol_offset, num, width) || !lim.take(num) ) return false;
  const u64 strings = h.symbol_offset + num * width;
  const u32 len = img.bytes.d(strings);
  if ( !img.bytes.has(strings, 4) || (len && len < 4) || !img.bytes.has(strings, len) ) return false;
  img.strings = img.bytes.part(strings, len);
  if ( num ) {
    img.symbol_map.resize(num);
    img.symbols.reserve(num);
  }
  for ( u64 i = 0; i < num; ) {
    const u64 off = h.symbol_offset + i * width;
    const auto v = img.bytes.part(off, width);
    symbol s{};
    s.index = i;
    if ( v.d(0) )
      s.name = v.fixed(0, 8);
    else if ( v.d(4) >= 4 )
      s.name = img.strings.string(v.d(4), lim);
    if ( !s.name.ptr && v.d(4) ) return false;
    s.value = v.d(8);
    s.section = big ? static_cast<i32>(v.d(12)) : v.w(12) >= 0xfffe ? static_cast<i32>(v.w(12)) - 65536 : v.w(12);
    s.type = v.w(p);
    s.storage = v.b(p + 2);
    s.aux_count = v.b(p + 3);
    if ( s.aux_count >= num - i || (s.section > 0 && static_cast<u32>(s.section) > h.section_count) ) return false;
    s.aux = img.bytes.part(off + width, s.aux_count * width);
    img.symbol_map[i] = img.symbols.size();
    for ( u32 j = 1; j <= s.aux_count; ++j ) img.symbol_map[i + j] = ~0u;
    img.symbols.push_back(s);
    i += 1 + s.aux_count;
  }
  return true;
}

inline text
section_name(view row, view strings, limits &lim)
{
  const auto name = row.fixed(0, 8);
  if ( name.len <= 1 || name.ptr[0] != '/' ) return name;
  const bool encoded = name.ptr[1] == '/';
  u64 pos = 0;
  for ( usize i = encoded ? 2 : 1; i < name.len; ++i ) {
    const char c = name.ptr[i];
    if ( !encoded ) {
      if ( c < '0' || c > '9' ) return name;
      pos = pos * 10 + c - '0';
    } else {
      const u32 digit = c >= 'A' && c <= 'Z'   ? c - 'A'
                        : c >= 'a' && c <= 'z' ? c - 'a' + 26
                        : c >= '0' && c <= '9' ? c - '0' + 52
                        : c == '+'             ? 62
                        : c == '/'             ? 63
                                               : 64;
      if ( digit == 64 ) return {};
      pos = pos * 64 + digit;
    }
  }
  return pos < 4 ? text{} : strings.string(pos, lim);
}

inline bool
sections(image &img, limits &lim)
{
  const auto &h = img.hdr;
  if ( !img.bytes.table(h.section_offset, h.section_count, 40) || !lim.take(h.section_count) ) return false;
  if ( h.section_count ) img.sections.reserve(h.section_count);
  for ( u64 i = 0; i < h.section_count; ++i ) {
    const auto v = img.bytes.part(h.section_offset + i * 40, 40);
    const auto name = section_name(v, img.strings, lim);
    const section s{ name, v.d(8), v.d(12), v.d(16), v.d(20), v.d(24), v.d(28), v.w(32), v.w(34), v.d(36) };
    const u64 extent = s.raw_size > s.size() ? s.raw_size : s.size();
    if ( !name.ptr || (s.stored() && !img.bytes.has(s.offset, s.stored())) || (!s.offset && s.raw_size && !(s.flags & 0x80))
         || !object_file::extent(s.rva, extent, false) || !object_file::extent(img.opt.image_base, s.rva + extent, h.wide) )
      return false;
    if ( h.kind != format::pe && s.stored() && !object_section(img, s, lim) ) return false;
    img.sections.push_back(s);
    u64 count = s.reloc_count, start = 0;
    if ( s.flags & 0x1000000 ) {
      count = img.bytes.d(s.reloc_offset);
      if ( s.reloc_count != 0xffff || count < 0x10000 ) return false;
      start = 1;
    }
    if ( count && (!s.reloc_offset || !img.bytes.table(s.reloc_offset, count, 10) || !lim.take(count)) ) return false;
    if ( img.relocations.empty() ) img.relocations.reserve(count - start);
    for ( u64 j = start; j < count; ++j ) {
      const auto r = img.bytes.part(s.reloc_offset + j * 10, 10);
      const u16 type = r.w(8);
      const bool pair = paired_relocation(h.machine, type);
      if ( type && !pair && !img.by_index(r.d(4)) ) return false;
      img.relocations.push_back(relocation{ static_cast<u32>(i + 1), r.d(0), r.d(4), type });
    }
    if ( s.line_count && (!s.line_offset || !img.bytes.table(s.line_offset, s.line_count, 6) || !lim.take(s.line_count)) ) return false;
    for ( u64 j = 0; j < s.line_count; ++j ) {
      const auto line = img.bytes.part(s.line_offset + j * 6, 6);
      img.lines.push_back(line_number{ static_cast<u32>(i + 1), line.d(0), line.w(4) });
    }
  }
  return true;
}

inline const char *
headers(image &img, view bytes, limits &lim)
{
  bytes.big = false;
  img.bytes = bytes;
  auto &h = img.hdr;
  h.kind = identify(bytes);
  if ( h.kind == format::unknown || h.kind == format::archive ) return "expected a PE image or COFF object";
  if ( h.kind == format::pe ) {
    const u64 stub = bytes.d(60);
    h.offset = stub + 4;
    img.dos_stub = bytes.part(0, stub);
  }
  const auto v = bytes.tail(h.offset);
  if ( v.len < 20 ) return "truncated COFF header";
  if ( h.kind == format::bigobj || h.kind == format::import ) {
    h.machine = v.w(6);
    h.wide = machine64(h.machine);
    h.timestamp = v.d(8);
    if ( h.kind == format::import ) return read_import(img, lim) ? nullptr : "invalid COFF import object";
    h.section_count = v.d(44);
    h.symbol_offset = v.d(48);
    h.symbol_count = v.d(52);
    h.section_offset = 56;
  } else {
    h.machine = v.w(0);
    h.wide = machine64(h.machine);
    h.section_count = v.w(2);
    h.timestamp = v.d(4);
    h.symbol_offset = v.d(8);
    h.symbol_count = v.d(12);
    h.optional_size = v.w(16);
    h.characteristics = v.w(18);
    h.section_offset = h.offset + 20 + h.optional_size;
    if ( h.kind == format::pe && (h.section_count > 96 || !optional(img, v.part(20, h.optional_size), lim)) )
      return "invalid PE optional header";
  }
  if ( !symbols(img, lim) ) return "invalid COFF symbol or string table";
  if ( !sections(img, lim) ) return "invalid COFF sections, relocations or lines";
  return nullptr;
}

}      // namespace micron::winpe::__impl
