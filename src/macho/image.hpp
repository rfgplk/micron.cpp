//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../array/constexprarray.hpp"
#include "../memory/pointers/shared.hpp"
#include "../object_file.hpp"

namespace micron::macho
{

using object_file::limits;
using object_file::result;
using object_file::text;
using object_file::view;

enum class format : u8 { unknown, thin32, thin64, fat32, fat64 };

constexpr format
identify(view bytes)
{
  bytes.big = false;
  switch ( bytes.d(0) ) {
  case 0xfeedface:
  case 0xcefaedfe:
    return format::thin32;
  case 0xfeedfacf:
  case 0xcffaedfe:
    return format::thin64;
  case 0xcafebabe:
  case 0xbebafeca:
    return format::fat32;
  case 0xcafebabf:
  case 0xbfbafeca:
    return format::fat64;
  default:
    return format::unknown;
  }
}

constexpr const char *
cpu_name(u32 cpu)
{
  switch ( cpu ) {
  case 1:
    return "vax";
  case 6:
    return "m68k";
  case 7:
    return "i386";
  case 0x1000007:
    return "x86_64";
  case 8:
    return "mips";
  case 10:
    return "m98k";
  case 11:
    return "hppa";
  case 12:
    return "arm";
  case 0x100000c:
    return "arm64";
  case 0x200000c:
    return "arm64_32";
  case 13:
    return "m88k";
  case 14:
    return "sparc";
  case 15:
    return "i860";
  case 18:
    return "powerpc";
  case 0x1000012:
    return "powerpc64";
  default:
    return "unknown";
  }
}

constexpr const char *
type_name(u32 type)
{
  static constexpr micron::constexpr_array<const char *, 15> names{
    "unknown", "object",     "executable", "fixed VM library", "core",    "preloaded executable", "dylib",    "dynamic linker",
    "bundle",  "dylib stub", "dSYM",       "kernel extension", "fileset", "GPU executable",       "GPU dylib"
  };
  return type < names.size() ? names[type] : names[0];
}

constexpr const char *
command_name(u32 type)
{
  static constexpr micron::constexpr_array<const char *, 58> names{ "unknown",
                                                                    "LC_SEGMENT",
                                                                    "LC_SYMTAB",
                                                                    "LC_SYMSEG",
                                                                    "LC_THREAD",
                                                                    "LC_UNIXTHREAD",
                                                                    "LC_LOADFVMLIB",
                                                                    "LC_IDFVMLIB",
                                                                    "LC_IDENT",
                                                                    "LC_FVMFILE",
                                                                    "LC_PREPAGE",
                                                                    "LC_DYSYMTAB",
                                                                    "LC_LOAD_DYLIB",
                                                                    "LC_ID_DYLIB",
                                                                    "LC_LOAD_DYLINKER",
                                                                    "LC_ID_DYLINKER",
                                                                    "LC_PREBOUND_DYLIB",
                                                                    "LC_ROUTINES",
                                                                    "LC_SUB_FRAMEWORK",
                                                                    "LC_SUB_UMBRELLA",
                                                                    "LC_SUB_CLIENT",
                                                                    "LC_SUB_LIBRARY",
                                                                    "LC_TWOLEVEL_HINTS",
                                                                    "LC_PREBIND_CKSUM",
                                                                    "LC_LOAD_WEAK_DYLIB",
                                                                    "LC_SEGMENT_64",
                                                                    "LC_ROUTINES_64",
                                                                    "LC_UUID",
                                                                    "LC_RPATH",
                                                                    "LC_CODE_SIGNATURE",
                                                                    "LC_SEGMENT_SPLIT_INFO",
                                                                    "LC_REEXPORT_DYLIB",
                                                                    "LC_LAZY_LOAD_DYLIB",
                                                                    "LC_ENCRYPTION_INFO",
                                                                    "LC_DYLD_INFO",
                                                                    "LC_LOAD_UPWARD_DYLIB",
                                                                    "LC_VERSION_MIN_MACOSX",
                                                                    "LC_VERSION_MIN_IPHONEOS",
                                                                    "LC_FUNCTION_STARTS",
                                                                    "LC_DYLD_ENVIRONMENT",
                                                                    "LC_MAIN",
                                                                    "LC_DATA_IN_CODE",
                                                                    "LC_SOURCE_VERSION",
                                                                    "LC_DYLIB_CODE_SIGN_DRS",
                                                                    "LC_ENCRYPTION_INFO_64",
                                                                    "LC_LINKER_OPTION",
                                                                    "LC_LINKER_OPTIMIZATION_HINT",
                                                                    "LC_VERSION_MIN_TVOS",
                                                                    "LC_VERSION_MIN_WATCHOS",
                                                                    "LC_NOTE",
                                                                    "LC_BUILD_VERSION",
                                                                    "LC_DYLD_EXPORTS_TRIE",
                                                                    "LC_DYLD_CHAINED_FIXUPS",
                                                                    "LC_FILESET_ENTRY",
                                                                    "LC_ATOM_INFO",
                                                                    "LC_FUNCTION_VARIANTS",
                                                                    "LC_FUNCTION_VARIANT_FIXUPS",
                                                                    "LC_TARGET_TRIPLE" };
  if ( type == 0x80000022 ) return "LC_DYLD_INFO_ONLY";
  type &= 0x7fffffff;
  return type < names.size() ? names[type] : names[0];
}

struct architecture {
  u32 cpu, subtype;
  u64 offset, size;
  u32 align, reserved;
};

inline result<vector<architecture>>
architectures(view v)
{
  const auto kind = identify(v);
  vector<architecture> out{};
  if ( kind == format::thin32 || kind == format::thin64 ) {
    v.big = v.b(0) == 0xfe;
    if ( !v.has(0, kind == format::thin64 ? 32 : 28) ) return "truncated Mach-O header";
    out.push_back(architecture{ v.d(4), v.d(8), 0, v.len, 0, 0 });
    return micron::move(out);
  }
  if ( kind == format::unknown ) return "bad Mach-O magic";
  v.big = v.b(0) == 0xca;
  const bool wide = kind == format::fat64;
  const u64 step = wide ? 32 : 20, n = v.d(4);
  if ( !n || n > 4096 || !v.table(8, n, step) ) return "invalid Mach-O architecture table";
  for ( u64 i = 0; i < n; ++i ) {
    const auto a = v.part(8 + i * step, step);
    const architecture row{ a.d(0), a.d(4), a.word(8, wide), a.word(wide ? 16 : 12, wide), a.d(wide ? 24 : 16), a.d(28) };
    if ( row.offset < 8 + n * step || !row.size || !v.has(row.offset, row.size) || row.align >= 64
         || (row.offset & ((1ull << row.align) - 1)) )
      return "invalid Mach-O slice range";
    for ( const auto &s : out )
      if ( row.offset < s.offset + s.size && s.offset < row.offset + row.size ) return "overlapping Mach-O slices";
    out.push_back(row);
  }
  return micron::move(out);
}

struct header {
  u32 cpu, subtype, type, count, command_bytes, flags, reserved;
  bool wide, big;
};

struct command {
  u32 type;
  u64 offset;
  view raw;
  text name{};
  view payload{};

  constexpr u32
  code() const
  {
    return type & 0x7fffffff;
  }
};

struct segment {
  text name;
  u64 address, size, offset, stored;
  u32 max_prot, protection, count, flags;

  constexpr u64
  file_address() const
  {
    return (flags & 1) && stored < size ? address + (size - stored) : address;
  }
};

struct section {
  text name, segment_name;
  u64 address, size;
  u32 offset, align, reloc_offset, reloc_count, flags, reserved1, reserved2, reserved3, segment_index;

  constexpr u32
  type() const
  {
    return flags & 255;
  }

  constexpr bool
  zero_fill() const
  {
    return type() == 1 || type() == 12 || type() == 18;
  }

  constexpr bool
  instructions() const
  {
    return (flags & 0x80000400) || type() == 8;
  }
};

struct symbol {
  text name, indirect_name;
  u64 value;
  u32 string_index;
  u16 desc;
  u8 type, section;

  constexpr bool
  stab() const
  {
    return type & 0xe0;
  }

  constexpr bool
  external() const
  {
    return type & 1;
  }

  constexpr bool
  defined() const
  {
    return !stab() && ((type & 14) == 14 || (type & 14) == 2);
  }
};

struct relocation {
  u32 section, address, index, value;
  u8 type, length;
  bool pc_relative, external, scattered;
};

struct export_entry {
  usize name_at, length;
  u64 flags, address, resolver, ordinal;
  text imported;
};

struct binding {
  text name;
  i64 ordinal, addend;
  u64 address;
  u8 type, flags;
  bool weak, lazy;
};

struct rebase {
  u64 address;
  u8 type;
};

struct chain_import {
  text name;
  i64 ordinal, addend;
  bool weak;
};

struct fixup {
  u64 address, raw, target;
  i64 addend;
  u32 ordinal;
  u16 format;
  bool bind, authenticated;
};

struct data_entry {
  u32 offset;
  u16 length, kind;
};

struct blob {
  u32 type, magic;
  view bytes;
};

struct thread_state {
  u32 flavor;
  view words;
};

struct build_tool {
  u32 tool, version;
};

struct module {
  text name;
  u32 external_start, external_count, reference_start, reference_count, local_start, local_count, reloc_start, reloc_count, init_term,
      init_term_count;
  u64 objc_address;
  u32 objc_size;
};

struct reference {
  u32 index, flags;
};

struct toc_entry {
  u32 symbol_index, module_index;
};

struct split_reference {
  u64 from_offset, to_offset, kind;
  u32 from_section, to_section;
  bool legacy;
};

struct optimization_hint {
  u64 kind;
  usize first, count;
};

struct function_variant {
  u32 table, kind, implementation;
  bool nested;
  view flags;
};

struct variant_fixup {
  u32 offset, segment, table, key, diversity;
  bool authenticated, address_diversity;
};

struct image {
  view bytes{};
  header hdr{};
  u64 base = 0, entry = 0, stack_size = 0, source_version = 0;
  shared_pointer<vector<u8>> symbol_pool{};
  bool has_entry = false;
  u32 platform = 0, minimum_os = 0, sdk = 0;
  view uuid{}, symtab{}, dysymtab{}, strings{};
  // NOTE: an empty chunk avoids the default page allocation for absent tables
  vector<command> commands{ chunk<byte>{} };
  vector<segment> segments{ chunk<byte>{} };
  vector<section> sections{ chunk<byte>{} };
  vector<symbol> symbols{ chunk<byte>{} };
  vector<relocation> relocations{ chunk<byte>{} };
  vector<u32> indirect{ chunk<byte>{} };
  vector<reference> references{ chunk<byte>{} }, hints{ chunk<byte>{} };
  vector<module> modules{ chunk<byte>{} };
  vector<toc_entry> toc{ chunk<byte>{} };
  vector<thread_state> threads{ chunk<byte>{} };
  vector<build_tool> tools{ chunk<byte>{} };
  vector<text> linker_options{ chunk<byte>{} };
  vector<u64> functions{ chunk<byte>{} };
  vector<data_entry> data_in_code{ chunk<byte>{} };
  vector<blob> signatures{ chunk<byte>{} };
  vector<char> export_names{ chunk<byte>{} };
  vector<export_entry> exports{ chunk<byte>{} };
  vector<binding> bindings{ chunk<byte>{} };
  vector<rebase> rebases{ chunk<byte>{} };
  vector<chain_import> imports{ chunk<byte>{} };
  vector<fixup> fixups{ chunk<byte>{} };
  vector<split_reference> split_references{ chunk<byte>{} };
  vector<optimization_hint> optimizations{ chunk<byte>{} };
  vector<u64> hint_arguments{ chunk<byte>{} };
  vector<function_variant> variants{ chunk<byte>{} };
  vector<variant_fixup> variant_fixups{ chunk<byte>{} };

  text
  name(const export_entry &e) const
  {
    return e.name_at < export_names.size() && e.length < export_names.size() - e.name_at ? text{ export_names.data() + e.name_at, e.length }
                                                                                         : text{};
  }

  view
  at_address(u64 va, u64 n) const
  {
    for ( const auto &s : segments )
      if ( va >= s.file_address() && va - s.file_address() < s.stored && n <= s.stored - (va - s.file_address()) )
        return bytes.part(s.offset + (va - s.file_address()), n);
    return {};
  }
};

}      // namespace micron::macho
