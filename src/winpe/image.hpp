//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../array/constexprarray.hpp"
#include "../object_file.hpp"

namespace micron::winpe
{

using object_file::limits;
using object_file::result;
using object_file::text;
using object_file::view;

enum class format : u8 { unknown, pe, coff, bigobj, import, archive };

constexpr const char *
machine_name(u16 machine, const char *fallback = "unknown")
{
  switch ( machine ) {
  case 0:
    return "neutral";
  case 0x184:
    return "alpha";
  case 0x284:
    return "alpha64";
  case 0x1d3:
    return "am33";
  case 0x8664:
    return "x86_64";
  case 0x1c0:
    return "arm";
  case 0xaa64:
    return "arm64";
  case 0xa641:
    return "arm64ec";
  case 0xa64e:
    return "arm64x";
  case 0x1c4:
    return "armv7";
  case 0xebc:
    return "ebc";
  case 0x14c:
    return "i386";
  case 0x200:
    return "ia64";
  case 0x6232:
    return "loongarch32";
  case 0x6264:
    return "loongarch64";
  case 0x9041:
    return "m32r";
  case 0x266:
    return "mips16";
  case 0x366:
    return "mipsfpu";
  case 0x466:
    return "mipsfpu16";
  case 0x1f0:
    return "powerpc";
  case 0x1f1:
    return "powerpcfp";
  case 0x160:
    return "r3000be";
  case 0x162:
    return "r3000";
  case 0x166:
    return "r4000";
  case 0x168:
    return "r10000";
  case 0x5032:
    return "riscv32";
  case 0x5064:
    return "riscv64";
  case 0x5128:
    return "riscv128";
  case 0x1a2:
    return "sh3";
  case 0x1a3:
    return "sh3dsp";
  case 0x1a6:
    return "sh4";
  case 0x1a8:
    return "sh5";
  case 0x1c2:
    return "thumb";
  case 0x169:
    return "wcemipsv2";
  default:
    return fallback;
  }
}

constexpr bool
machine64(u16 m)
{
  return m == 0x8664 || m == 0xaa64 || m == 0xa641 || m == 0xa64e || m == 0x284 || m == 0x200 || m == 0x6264 || m == 0x5064;
}

constexpr format
probe(view v)
{
  v.big = false;
  if ( v.w(0) == 0x5a4d ) return format::pe;
  if ( v.q(0) == 0x0a3e686372613c21ull ) return format::archive;
  if ( v.d(0) == 0xffff0000 ) return v.w(4) >= 2 ? format::bigobj : format::import;
  if ( v.len >= 20 && machine_name(v.w(0), nullptr) && !v.w(16) && (v.w(2) || v.d(8)) ) return format::coff;
  return format::unknown;
}

constexpr format
identify(view v)
{
  const auto kind = probe(v);
  v.big = false;
  if ( kind == format::pe && (v.d(60) < 64 || v.d(v.d(60)) != 0x4550) ) return format::unknown;
  if ( kind == format::bigobj && (v.len < 56 || v.q(12) != 0x4ba9baeed1baa1c7ull || v.q(20) != 0xb8dca46af6fa20afull) )
    return format::unknown;
  if ( kind == format::coff && !v.w(0) && !v.table(20, v.w(2), 40) ) return format::unknown;
  return kind;
}

struct header {
  format kind{};
  u16 machine = 0, characteristics = 0, optional_size = 0;
  u32 timestamp = 0, section_count = 0, symbol_offset = 0, symbol_count = 0;
  u64 offset = 0, section_offset = 0;
  bool wide = false;

  constexpr bool
  dll() const
  {
    return characteristics & 0x2000;
  }
};

struct optional_header {
  u16 magic;
  u8 linker_major, linker_minor;
  u32 code_size, initialized_size, uninitialized_size, entry, code_base, data_base;
  u64 image_base;
  u32 section_alignment, file_alignment;
  u16 os_major, os_minor, image_major, image_minor, subsystem_major, subsystem_minor;
  u32 win32_version, image_size, headers_size, checksum;
  u16 subsystem, dll_flags;
  u64 stack_reserve, stack_commit, heap_reserve, heap_commit;
  u32 loader_flags, directory_count;
};

struct directory {
  u32 rva, size;
};

constexpr const char *
directory_name(u32 index)
{
  static constexpr micron::constexpr_array<const char *, 16> names{
    "exports",        "imports", "resources",          "exceptions",    "certificates", "base relocations", "debug", "architecture",
    "global pointer", "TLS",     "load configuration", "bound imports", "IAT",          "delay imports",    "CLR",   "reserved"
  };
  return index < 16 ? names[index] : "extension";
}

struct section {
  text name;
  u32 virtual_size, rva, raw_size, offset, reloc_offset, line_offset;
  u16 reloc_count, line_count;
  u32 flags;

  constexpr bool
  instructions() const
  {
    return flags & 0x20000020;
  }

  constexpr u32
  stored() const
  {
    return offset ? raw_size : 0;
  }

  constexpr u32
  size() const
  {
    return virtual_size ? virtual_size : raw_size;
  }
};

struct symbol {
  text name;
  u32 index, value;
  i32 section;
  u16 type;
  u8 storage, aux_count;
  view aux;

  constexpr bool
  function() const
  {
    return (type & 0x30) == 0x20;
  }

  constexpr u32
  function_size() const
  {
    return function() && storage == 2 && section > 0 ? aux.d(4) : 0;
  }

  constexpr bool
  definition() const
  {
    return storage == 3 && !type && section > 0 && aux_count;
  }

  constexpr u32
  comdat_section() const
  {
    return aux.w(12) | (aux.len == 20u * aux_count ? static_cast<u32>(aux.w(16)) << 16 : 0);
  }

  constexpr u8
  selection() const
  {
    return aux.b(14);
  }

  constexpr u32
  tag_index() const
  {
    return aux.d(0);
  }

  constexpr u32
  weak_search() const
  {
    return aux.d(4);
  }

  constexpr u32
  next_function() const
  {
    return aux.d(12);
  }

  constexpr u32
  line_pointer() const
  {
    return aux.d(8);
  }

  constexpr u16
  line_number() const
  {
    return aux.w(4);
  }

  constexpr u32
  section_length() const
  {
    return aux.d(0);
  }

  constexpr u16
  section_relocs() const
  {
    return aux.w(4);
  }

  constexpr u16
  section_lines() const
  {
    return aux.w(6);
  }

  constexpr u32
  checksum() const
  {
    return aux.d(8);
  }

  constexpr u32
  token_index() const
  {
    return aux.d(2);
  }

  text
  filename() const
  {
    return storage == 103 ? aux.fixed(0, aux.len) : text{};
  }
};

constexpr bool
paired_relocation(u16 machine, u16 type)
{
  switch ( machine ) {
  case 0x8664:
    return type == 15;
  case 0x200:
    return type == 0x1f;
  case 0x1c0:
  case 0x1c2:
  case 0x1c4:
    return type == 0x16;
  case 0x1a2:
  case 0x1a3:
  case 0x1a6:
  case 0x1a8:
    return type == 0x18;
  case 0x1f0:
  case 0x1f1:
    return (type & 255) == 0x12;
  case 0x160:
  case 0x162:
  case 0x166:
  case 0x168:
  case 0x169:
  case 0x266:
  case 0x366:
  case 0x466:
    return type == 0x25;
  case 0x9041:
    return type == 11;
  default:
    return false;
  }
}

struct relocation {
  u32 section, address, index;
  u16 type;
};

struct line_number {
  u32 section, address_or_index;
  u16 line;
};

struct base_relocation {
  u32 rva;
  u16 type, adjustment;
};

struct export_entry {
  text name, forwarder;
  u32 ordinal, rva;
};

struct import_entry {
  text library, name;
  u32 iat;
  u16 hint_or_ordinal;
  bool ordinal, delayed;
};

struct import_descriptor {
  text library;
  u32 lookup, iat, timestamp, forwarder_chain, attributes, handle, bound, unload;
  bool delayed;
};

struct bound_import {
  text name;
  u32 timestamp;
  u16 forwarders;
  bool reference;
};

struct short_import {
  text name, library, export_as;
  u16 hint_or_ordinal;
  u8 type, name_type;
};

struct certificate {
  u16 revision, type;
  view data;
};

struct runtime_function {
  u32 begin, end, unwind, handler_data, prolog_end;
};

struct directive {
  text value;
  bool utf8;
};

struct frame_data {
  u32 start, size, locals;
  u16 params;
  u8 prolog, registers, frame;
  bool seh, use_bp;
};

struct debug_entry {
  u32 flags, timestamp;
  u16 major, minor;
  u32 type, rva, offset;
  view bytes, guid;
  u32 age;
  text path;
};

struct tls_directory {
  u64 start, end, index, callbacks;
  u32 zero_fill, flags;
};

struct load_config {
  view raw;
  u32 size, timestamp;
  u16 major, minor;
  u32 clear_flags, set_flags, timeout;
  u64 free_threshold, total_threshold, lock_prefix, max_allocation, virtual_threshold, affinity;
  u32 heap_flags;
  u16 csd_version, dependent_flags;
  u64 edit_list, cookie, handlers, handler_count, guard_check, guard_dispatch, guard_table, guard_count;
  u32 guard_flags;
  view integrity;
  u64 taken_iat, taken_count, long_jump, long_jump_count;
};

struct clr_header {
  u32 size;
  u16 major, minor;
  directory metadata;
  u32 flags, entry;
  directory resources, strong_name, code_manager, vtable_fixups, export_jumps, native_header;
};

struct resource {
  u32 parent, id;
  view name;
  u32 rva, size, codepage, reserved;
  bool directory;
  view data;
};

struct image {
  view bytes{}, dos_stub{}, strings{};
  header hdr{};
  optional_header opt{};
  short_import imported{};
  tls_directory tls{};
  load_config config{};
  clr_header clr{};
  text dll_name{};
  // NOTE: an empty chunk avoids the default page allocation for absent tables
  vector<directory> directories{ chunk<byte>{} };
  vector<section> sections{ chunk<byte>{} };
  vector<symbol> symbols{ chunk<byte>{} };
  vector<u32> symbol_map{ chunk<byte>{} };
  vector<relocation> relocations{ chunk<byte>{} };
  vector<line_number> lines{ chunk<byte>{} };
  vector<base_relocation> bases{ chunk<byte>{} };
  vector<export_entry> exports{ chunk<byte>{} };
  vector<import_entry> imports{ chunk<byte>{} };
  vector<import_descriptor> libraries{ chunk<byte>{} };
  vector<bound_import> bound{ chunk<byte>{} };
  vector<certificate> certificates{ chunk<byte>{} };
  vector<runtime_function> exceptions{ chunk<byte>{} };
  vector<debug_entry> debug{ chunk<byte>{} };
  vector<u64> callbacks{ chunk<byte>{} }, iat{ chunk<byte>{} };
  vector<resource> resources{ chunk<byte>{} };
  vector<frame_data> frames{ chunk<byte>{} };
  vector<u32> handlers{ chunk<byte>{} };
  vector<directive> directives{ chunk<byte>{} };
  vector<view> managed_sections{ chunk<byte>{} };

  const symbol *
  by_index(u32 i) const
  {
    return i < symbol_map.size() && symbol_map[i] < symbols.size() ? &symbols[symbol_map[i]] : nullptr;
  }

  view
  at_rva(u64 rva) const
  {
    if ( rva < opt.headers_size ) return bytes.part(rva, opt.headers_size - rva);
    for ( const auto &s : sections )
      if ( rva >= s.rva && rva - s.rva < s.stored() ) return bytes.part(s.offset + (rva - s.rva), s.stored() - (rva - s.rva));
    return {};
  }

  view
  at_va(u64 va) const
  {
    return va >= opt.image_base ? at_rva(va - opt.image_base) : view{};
  }

  view
  data(u32 i) const
  {
    if ( i >= directories.size() ) return {};
    const auto &d = directories[i];
    return i == 4 ? bytes.part(d.rva, d.size) : at_rva(d.rva).part(0, d.size);
  }
};

}      // namespace micron::winpe
