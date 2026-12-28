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
read_segment(image &img, command &cmd, limits &lim)
{
  const auto v = cmd.raw;
  const bool wide = cmd.code() == 25;
  const u32 step = wide ? 80 : 68, start = wide ? 72 : 56, p = start - 16, w = wide ? 8 : 4;
  if ( !v.has(0, start) || wide != img.hdr.wide ) return false;
  cmd.name = v.fixed(8, 16);
  const segment seg{ cmd.name,   v.word(24, wide), v.word(24 + w, wide), v.word(24 + 2 * w, wide), v.word(24 + 3 * w, wide), v.d(p),
                     v.d(p + 4), v.d(p + 8),       v.d(p + 12) };
  if ( !object_file::extent(seg.address, seg.size, wide) || (seg.stored > seg.size && img.hdr.type != 1)
       || !img.bytes.has(seg.offset, seg.stored) || !v.table(start, seg.count, step) || !lim.take(seg.count) )
    return false;
  if ( object_file::equal(seg.name, "__TEXT") || (seg.offset == 0 && seg.stored && img.segments.empty()) ) img.base = seg.address;
  for ( u64 i = 0; i < seg.count; ++i ) {
    const auto s = v.part(start + i * step, step);
    const u32 k = 32 + w * 2;
    const section row{ s.fixed(0, 16),
                       s.fixed(16, 16),
                       s.word(32, wide),
                       s.word(32 + w, wide),
                       s.d(k),
                       s.d(k + 4),
                       s.d(k + 8),
                       s.d(k + 12),
                       s.d(k + 16),
                       s.d(k + 20),
                       s.d(k + 24),
                       s.d(k + 28),
                       static_cast<u32>(img.segments.size()) };
    if ( !object_file::extent(row.address, row.size, wide) || row.align >= 64
         || (row.reloc_count && !img.bytes.table(row.reloc_offset, row.reloc_count, 8)) )
      return false;
    if ( row.size && !row.zero_fill() && !((img.hdr.type == 9 || img.hdr.type == 10) && !seg.stored) ) {
      if ( !img.bytes.has(row.offset, row.size) || row.offset < seg.offset || row.offset - seg.offset > seg.stored
           || row.size > seg.stored - (row.offset - seg.offset) )
        return false;
    }
    img.sections.push_back(row);
  }
  img.segments.push_back(seg);
  return true;
}

inline bool
read_thread(image &img, view v, limits &lim)
{
  u64 at = 8;
  while ( at < v.len ) {
    if ( !v.has(at, 8) || !lim.take() ) return false;
    const auto flavor = v.d(at);
    const auto words = v.part(at + 8, 4ull * v.d(at + 4));
    if ( !words.ptr ) return false;
    img.threads.push_back(thread_state{ flavor, words });
    const u32 cpu = img.hdr.cpu;
    const u32 pc = cpu == 7 && flavor == 1                                           ? 40
                   : cpu == 0x1000007 && flavor == 4                                 ? 128
                   : cpu == 12 && flavor == 1                                        ? 60
                   : (cpu == 0x100000c || cpu == 0x200000c) && flavor == 6           ? 256
                   : (cpu == 18 && flavor == 1) || (cpu == 0x1000012 && flavor == 5) ? 0
                                                                                     : ~0u;
    if ( pc != ~0u && !img.has_entry && img.hdr.type != 4 ) {
      if ( !words.has(pc, img.hdr.wide ? 8 : 4) ) return false;
      img.entry = words.word(pc, img.hdr.wide);
      img.has_entry = true;
    }
    at += 8 + words.len;
  }
  return at > 8;
}

inline bool
read_command(image &img, command &cmd, limits &lim)
{
  const auto v = cmd.raw;
  const auto kind = cmd.code();
  const auto name = [&](u32 min, u32 field = 8) {
    if ( v.d(field) < min ) return false;
    cmd.name = v.string(v.d(field), lim);
    return cmd.name.ptr != nullptr;
  };
  switch ( kind ) {
  case 1:
  case 25:
    return read_segment(img, cmd, lim);
  case 2:
    if ( img.symtab.ptr || v.len < 24 || !img.bytes.table(v.d(8), v.d(12), img.hdr.wide ? 16 : 12) ) return false;
    img.symtab = v;
    img.strings = img.bytes.part(v.d(16), v.d(20));
    return img.strings.ptr;
  case 4:
  case 5:
    return read_thread(img, v, lim);
  case 6:
  case 7:
    return name(20);
  case 9:
    return name(16);
  case 11:
    if ( img.dysymtab.ptr || v.len < 80 ) return false;
    img.dysymtab = v;
    return true;
  case 12:
  case 13:
  case 24:
  case 31:
  case 32:
  case 35:
    return name(24);
  case 14:
  case 15:
  case 18:
  case 19:
  case 20:
  case 21:
  case 28:
  case 39:
  case 57:
    return name(12);
  case 16:
    return name(20) && v.has(v.d(16), (v.d(12) + 7ull) / 8);
  case 17:
    return v.len >= 40;
  case 22:
    if ( v.len < 16 ) return false;
    cmd.payload = img.bytes.part(v.d(8), 4ull * v.d(12));
    return cmd.payload.ptr;
  case 23:
    return v.len >= 12;
  case 26:
    return v.len >= 72;
  case 27:
    img.uuid = v.part(8, 16);
    return img.uuid.ptr;
  case 33:
  case 44:
    if ( v.len < (kind == 44 ? 24 : 20) ) return false;
    break;
  case 34:
    if ( v.len < 48 ) return false;
    for ( u32 j = 8; j < 48; j += 8 )
      if ( v.d(j + 4) && !img.bytes.has(v.d(j), v.d(j + 4)) ) return false;
    return true;
  case 36:
  case 37:
  case 47:
  case 48:
    img.platform = kind == 36 ? 1 : kind == 37 ? 2 : kind == 47 ? 3 : 4;
    img.minimum_os = v.d(8);
    img.sdk = v.d(12);
    return v.len >= 16;
  case 40:
    img.stack_size = v.q(16);
    return v.len >= 24;
  case 42:
    img.source_version = v.q(8);
    return v.len >= 16;
  case 45: {
    if ( v.len < 12 || !lim.take(v.d(8)) ) return false;
    u64 at = 12;
    for ( u32 i = 0; i < v.d(8); ++i ) {
      const auto opt = v.string(at, lim);
      if ( !opt.ptr ) return false;
      img.linker_options.push_back(opt);
      at += opt.len + 1;
    }
    return true;
  }
  case 49:
    if ( v.len < 40 ) return false;
    cmd.name = v.fixed(8, 16);
    cmd.payload = img.bytes.part(v.q(24), v.q(32));
    return cmd.payload.ptr;
  case 50:
    img.platform = v.d(8);
    img.minimum_os = v.d(12);
    img.sdk = v.d(16);
    if ( !v.table(24, v.d(20), 8) || !lim.take(v.d(20)) ) return false;
    for ( u64 i = 0; i < v.d(20); ++i ) img.tools.push_back(build_tool{ v.d(24 + i * 8), v.d(28 + i * 8) });
    return true;
  case 53:
    return name(32, 24) && img.bytes.has(v.q(16), 1);
  case 3:
  case 29:
  case 30:
  case 38:
  case 41:
  case 43:
  case 46:
  case 51:
  case 52:
  case 54:
  case 55:
  case 56:
    break;
  default:
    return true;
  }
  if ( v.len < 16 ) return false;
  cmd.payload = img.bytes.part(v.d(8), v.d(12));
  return cmd.payload.ptr;
}

inline const char *
read_commands(image &img, view v, limits &lim)
{
  const auto f = identify(v);
  if ( f != format::thin32 && f != format::thin64 ) return "expected a thin Mach-O slice";
  const bool wide = f == format::thin64;
  v.big = v.b(0) == 0xfe;
  img.bytes = v;
  img.hdr = { v.d(4), v.d(8), v.d(12), v.d(16), v.d(20), v.d(24), wide ? v.d(28) : 0, wide, v.big };
  const u64 header_size = wide ? 32 : 28;
  const auto cmds = v.part(header_size, img.hdr.command_bytes);
  if ( !cmds.table(0, img.hdr.count, 8) || !lim.take(img.hdr.count) ) return "invalid Mach-O load command table";
  img.commands.reserve(img.hdr.count);
  u64 at = 0;
  for ( u32 i = 0; i < img.hdr.count; ++i ) {
    const u32 size = cmds.d(at + 4);
    if ( size < 8 || (size & (wide ? 7 : 3)) || !cmds.has(at, size) ) return "invalid Mach-O load command size";
    command cmd{ cmds.d(at), header_size + at, cmds.part(at, size) };
    if ( !read_command(img, cmd, lim) ) return "invalid Mach-O load command payload";
    img.commands.push_back(cmd);
    at += size;
  }
  if ( at != cmds.len ) return "inconsistent Mach-O load command count";
  for ( const auto &c : img.commands )
    if ( c.code() == 40 ) {
      img.entry = img.base;
      if ( !object_file::add(img.entry, c.raw.q(8)) || !object_file::extent(img.entry, 0, wide) ) return "Mach-O entry address overflow";
      img.has_entry = true;
    }
  return nullptr;
}

}      // namespace micron::macho::__impl
