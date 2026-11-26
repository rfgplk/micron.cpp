//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "read/image.hpp"

namespace micron::elf::constrained
{
enum class status : u8 { ok, invalid, unsupported, quota, unresolved, io };
inline constexpr usize max_image = 4 * 1024 * 1024, max_mapping = 16 * 1024 * 1024;
inline constexpr usize max_segments = 32, max_sections = 128, max_symbols = 1024, max_relocations = 1024;

struct limits {
  usize image_bytes = max_image, mapping_bytes = max_mapping;
  usize segments = max_segments, sections = max_sections, symbols = max_symbols, relocations = max_relocations;
};

struct layout {
  phdr_t loads[max_segments]{};
  usize count = 0, bytes = 0;
  u64 entry = 0, relocation_file = 0, relocation_count = 0, relro_begin = 0, relro_end = 0;
};

namespace __impl
{
inline bool
range(u64 offset, u64 size, u64 limit)
{
  return offset <= limit && size <= limit - offset;
}

inline u64
floor(u64 n)
{
  return n & ~u64{ 4095 };
}

inline u64
ceil(u64 n)
{
  return (n + 4095) & ~u64{ 4095 };
}

inline bool
overlap(u64 a, u64 an, u64 b, u64 bn)
{
  return an && bn && a < b + bn && b < a + an;
}

template<class T>
bool
record(const read::source &source, u64 at, T &out)
{
  const auto bytes = source.at(at, sizeof(T));
  if ( bytes.len != sizeof(T) ) return false;
  micron::bytecpy(reinterpret_cast<u8 *>(&out), bytes.ptr, sizeof(T));
  return true;
}

inline const phdr_t *
cover(const layout &image, u64 address, u64 bytes, u32 flags, bool file = false)
{
  for ( usize i = 0; i < image.count; ++i ) {
    const auto &p = image.loads[i];
    const auto size = file ? p.filesz : p.memsz;
    if ( (p.flags & flags) == flags && address >= p.vaddr && range(address - p.vaddr, bytes, size) ) return &p;
  }
  return nullptr;
}

inline bool
file_at(const layout &image, u64 address, u64 bytes, u64 &out)
{
  const auto *p = cover(image, address, bytes, pf_r, true);
  if ( !p ) return false;
  out = p->offset + address - p->vaddr;
  return true;
}

inline bool
name(const read::source &source, const shdr_t &strings, u32 at)
{
  if ( at >= strings.size ) return false;
  const auto bytes = source.at(strings.offset + at, strings.size - at);
  for ( usize i = 0; i < bytes.len && i < 256; ++i )
    if ( !bytes.ptr[i] ) return true;
  return false;
}

inline bool
named(const read::source &source, const shdr_t &strings, u32 at, const char *expected)
{
  if ( at >= strings.size ) return false;
  const auto bytes = source.at(strings.offset + at, strings.size - at);
  for ( usize i = 0; i < bytes.len && i < 256; ++i ) {
    if ( bytes.ptr[i] != static_cast<u8>(expected[i]) ) return false;
    if ( !bytes.ptr[i] ) return true;
  }
  return false;
}
}      // namespace __impl

// Direct-entry amd64 ET_DYN profile: no imports, TLS, constructors or symbol
// resolvers. Only R_X86_64_RELATIVE relocations into writable non-code storage.
// Borrowed bytes must remain immutable for the operation. No allocation, I/O,
// mapping, executable entry, host-symbol discovery or exception path is used.
// Section tables are required; extended counts and compressed metadata are not.
[[nodiscard]] inline status
validate(const u8 *bytes, usize size, layout &out, const limits &limit = {})
{
  using namespace __impl;
#if !defined(__micron_arch_amd64)
  (void)bytes;
  (void)size;
  (void)out;
  (void)limit;
  return status::unsupported;
#else
  if ( !limit.image_bytes || limit.image_bytes > max_image || !limit.mapping_bytes || limit.mapping_bytes > max_mapping || !limit.segments
       || limit.segments > max_segments || !limit.sections || limit.sections > max_sections || !limit.symbols || limit.symbols > max_symbols
       || limit.relocations > max_relocations )
    return status::invalid;
  if ( size > limit.image_bytes ) return status::quota;
  if ( !bytes || size < sizeof(ehdr_t) ) return status::invalid;
  const read::source source(bytes, size);
  const auto opened = read::open_image(source);
  if ( opened.is_second() ) return status::invalid;
  const auto &header = opened.cast<read::image>().hdr;
  if ( header.cls != fmt_class::elf64 || header.data != fmt_data::lsb || header.machine != em_x86_64 || header.type != et_dyn
       || header.osabi || header.abiversion )
    return status::unsupported;
  if ( header.version != ev_current || header.flags || header.ehsize != sizeof(ehdr_t) || header.phentsize != sizeof(phdr_t)
       || !header.phnum || header.phoff < sizeof(ehdr_t) || header.shentsize != sizeof(shdr_t) || !header.shnum
       || header.shoff < sizeof(ehdr_t) || !header.shstrndx || header.shstrndx >= header.shnum )
    return status::invalid;
  if ( header.phnum > limit.segments || header.shnum > limit.sections ) return status::quota;
  if ( !range(header.phoff, u64(header.phnum) * sizeof(phdr_t), size) || !range(header.shoff, u64(header.shnum) * sizeof(shdr_t), size) )
    return status::invalid;
  layout candidate;
  candidate.entry = header.entry;
  phdr_t dynamic{}, relro{};
  bool have_dynamic = false, have_relro = false, have_stack = false;
  for ( u32 i = 0; i < header.phnum; ++i ) {
    phdr_t p;
    if ( !record(source, header.phoff + i * sizeof(phdr_t), p) ) return status::invalid;
    if ( p.flags & ~(pf_r | pf_w | pf_x) || (p.flags & (pf_w | pf_x)) == (pf_w | pf_x) || !range(p.offset, p.filesz, size)
         || !range(p.vaddr, p.memsz, max_mapping) || (p.align && (p.align & (p.align - 1))) )
      return status::invalid;
    if ( p.type == pt_load ) {
      if ( !p.memsz || p.filesz > p.memsz || !(p.flags & pf_r) || p.align != 4096 || (p.vaddr & 4095) != (p.offset & 4095) )
        return status::invalid;
      const u64 begin = floor(p.vaddr), end = ceil(p.vaddr + p.memsz);
      if ( end > limit.mapping_bytes ) return status::quota;
      for ( usize j = 0; j < candidate.count; ++j ) {
        const auto &other = candidate.loads[j];
        if ( overlap(begin, end - begin, floor(other.vaddr), ceil(other.vaddr + other.memsz) - floor(other.vaddr)) ) return status::invalid;
      }
      candidate.loads[candidate.count++] = p;
      if ( end > candidate.bytes ) candidate.bytes = end;
    } else if ( p.type == pt_dynamic ) {
      if ( have_dynamic || !p.filesz || p.filesz != p.memsz || p.filesz % sizeof(dyn_t) || p.filesz > 64 * sizeof(dyn_t) )
        return status::invalid;
      have_dynamic = true;
      dynamic = p;
    } else if ( p.type == pt_gnu_relro ) {
      if ( have_relro || !p.memsz || p.filesz != p.memsz ) return status::invalid;
      have_relro = true;
      relro = p;
    } else if ( p.type == pt_gnu_stack ) {
      if ( have_stack || p.flags != (pf_r | pf_w) || p.filesz || p.memsz ) return status::invalid;
      have_stack = true;
    } else if ( p.type != pt_null && p.type != pt_note && p.type != pt_gnu_property && p.type != pt_gnu_eh_frame && p.type != pt_phdr )
      return status::unsupported;
  }
  if ( !candidate.count || !have_dynamic || !have_stack || !cover(candidate, 0, sizeof(ehdr_t), pf_r, true)
       || !cover(candidate, header.entry, 1, pf_r | pf_x, true) )
    return status::invalid;
  u64 offset;
  if ( !file_at(candidate, dynamic.vaddr, dynamic.filesz, offset) || offset != dynamic.offset ) return status::invalid;
  if ( have_relro ) {
    if ( !cover(candidate, relro.vaddr, relro.memsz, pf_r | pf_w) ) return status::invalid;
    // Linux RELRO rounds its end down: bytes beyond it may contain mutable data.
    candidate.relro_begin = floor(relro.vaddr);
    candidate.relro_end = floor(relro.vaddr + relro.memsz);
  }
  shdr_t sections[max_sections]{};
  for ( u32 i = 0; i < header.shnum; ++i ) {
    auto &s = sections[i];
    if ( !record(source, header.shoff + i * sizeof(shdr_t), s) ) return status::invalid;
    if ( s.type != sht_nobits && !range(s.offset, s.size, size) ) return status::invalid;
    if ( s.addralign && (s.addralign & (s.addralign - 1)) ) return status::invalid;
    if ( s.flags & (shf_tls | shf_compressed) || s.type == sht_init_array || s.type == sht_fini_array || s.type == sht_preinit_array )
      return status::unsupported;
    if ( s.flags & shf_alloc ) {
      const u32 flags = pf_r | ((s.flags & shf_write) ? pf_w : 0) | ((s.flags & shf_execinstr) ? pf_x : 0);
      if ( !cover(candidate, s.addr, s.size, flags, s.type != sht_nobits) ) return status::invalid;
      if ( s.type != sht_nobits && (!file_at(candidate, s.addr, s.size, offset) || offset != s.offset) ) return status::invalid;
    }
  }
  const auto &zero = sections[0], &names = sections[header.shstrndx];
  if ( zero.name || zero.type || zero.flags || zero.addr || zero.offset || zero.size || zero.link || zero.info || zero.addralign
       || zero.entsize || names.type != sht_strtab || !names.size || names.size > 32768 )
    return status::invalid;
  u64 dynsym = 0, dynstr = 0, dynstr_size = 0;
  usize symbols = 0;
  for ( u32 i = 1; i < header.shnum; ++i ) {
    const auto &s = sections[i];
    if ( !name(source, names, s.name) ) return status::invalid;
    for ( const char *blocked : { ".init", ".fini", ".ctors", ".dtors" } )
      if ( named(source, names, s.name, blocked) ) return status::unsupported;
    if ( s.type != sht_symtab && s.type != sht_dynsym ) continue;
    if ( s.entsize != sizeof(sym_t) || s.size % sizeof(sym_t) || !s.size || s.link >= header.shnum ) return status::invalid;
    const auto &strings = sections[s.link];
    if ( strings.type != sht_strtab || !strings.size || strings.size > 32768 ) return status::invalid;
    const usize count = s.size / sizeof(sym_t);
    if ( count > limit.symbols - symbols ) return status::quota;
    symbols += count;
    if ( s.type == sht_dynsym ) {
      if ( dynsym || !(s.flags & shf_alloc) || !(strings.flags & shf_alloc) ) return status::invalid;
      dynsym = s.addr;
      dynstr = strings.addr;
      dynstr_size = strings.size;
    }
    for ( usize j = 0; j < count; ++j ) {
      sym_t symbol;
      if ( !record(source, s.offset + j * sizeof(sym_t), symbol) || !name(source, strings, symbol.name) ) return status::invalid;
      const u8 type = elf_st_type(symbol.info);
      if ( type == stt_tls || type == stt_gnu_ifunc ) return status::unsupported;
      if ( symbol.shndx == shn_undef ) {
        if ( j ) return status::unresolved;
        if ( symbol.name || symbol.info || symbol.other || symbol.value || symbol.size ) return status::invalid;
      } else if ( symbol.shndx >= header.shnum && symbol.shndx != shn_abs )
        return status::invalid;
      else if ( type == stt_func && (!symbol.size || !cover(candidate, symbol.value, symbol.size, pf_r | pf_x, true)) )
        return status::invalid;
    }
  }
  if ( !dynsym ) return status::invalid;
  dyn_t tags[64]{};
  usize tag_count = 0;
  bool terminated = false;
  u64 rela = 0, relasz = 0, relaent = 0, relacount = 0;
  bool have_symtab = false, have_strtab = false, have_syment = false, have_strsz = false;
  for ( usize i = 0; i < dynamic.filesz / sizeof(dyn_t); ++i ) {
    dyn_t d;
    if ( !record(source, dynamic.offset + i * sizeof(dyn_t), d) ) return status::invalid;
    if ( d.tag == dt_null ) {
      if ( d.un.val ) return status::invalid;
      terminated = true;
      continue;
    }
    if ( terminated ) return status::invalid;
    for ( usize j = 0; j < tag_count; ++j )
      if ( tags[j].tag == d.tag ) return status::invalid;
    tags[tag_count++] = d;
    switch ( d.tag ) {
    case dt_symtab:
      have_symtab = d.un.val == dynsym;
      if ( !have_symtab ) return status::invalid;
      break;
    case dt_strtab:
      have_strtab = d.un.val == dynstr;
      if ( !have_strtab ) return status::invalid;
      break;
    case dt_syment:
      have_syment = d.un.val == sizeof(sym_t);
      if ( !have_syment ) return status::invalid;
      break;
    case dt_strsz:
      have_strsz = d.un.val == dynstr_size;
      if ( !have_strsz ) return status::invalid;
      break;
    case dt_debug:
      if ( d.un.val ) return status::unsupported;
      break;
    case dt_flags:
      if ( d.un.val & ~df_bind_now ) return status::unsupported;
      break;
    case dt_flags_1:
      if ( d.un.val & ~(df_1_now | df_1_pie) ) return status::unsupported;
      break;
    case dt_gnu_hash:
    case dt_hash:
      if ( !file_at(candidate, d.un.val, d.tag == dt_hash ? 8 : 16, offset) ) return status::invalid;
      break;      // No hash-based lookup or ambient resolver is used by this profile.
    case dt_rela:
      rela = d.un.val;
      break;
    case dt_relasz:
      relasz = d.un.val;
      break;
    case dt_relaent:
      relaent = d.un.val;
      break;
    case dt_relacount:
      relacount = d.un.val;
      break;
    default:
      return status::unsupported;
    }
  }
  if ( !terminated || !have_symtab || !have_strtab || !have_syment || !have_strsz ) return status::invalid;
  if ( rela || relasz || relaent || relacount ) {
    if ( !rela || !relasz || relaent != sizeof(rela_t) || relasz % sizeof(rela_t) || relacount > relasz / sizeof(rela_t) )
      return status::invalid;
    candidate.relocation_count = relasz / sizeof(rela_t);
    if ( candidate.relocation_count > limit.relocations ) return status::quota;
    if ( !file_at(candidate, rela, relasz, candidate.relocation_file) ) return status::invalid;
    for ( usize i = 0; i < candidate.relocation_count; ++i ) {
      rela_t r;
      if ( !record(source, candidate.relocation_file + i * sizeof(rela_t), r) ) return status::invalid;
      if ( r.info != 8 ) return status::unsupported;      // R_X86_64_RELATIVE, symbol index zero.
      if ( r.offset % 8 || !cover(candidate, r.offset, 8, pf_r | pf_w) || r.addend < 0
           || !cover(candidate, static_cast<u64>(r.addend), 1, pf_r) )
        return status::invalid;
      for ( usize j = 0; j < i; ++j ) {
        rela_t previous;
        if ( !record(source, candidate.relocation_file + j * sizeof(rela_t), previous) || previous.offset == r.offset )
          return status::invalid;
      }
    }
  }
  out = candidate;
  return status::ok;
#endif
}
}      // namespace micron::elf::constrained
