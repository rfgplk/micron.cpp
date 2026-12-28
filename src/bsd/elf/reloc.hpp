//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../memory/addr.hpp"
#include "../../memory/cmemory.hpp"

#include "address.hpp"
#include "bits.hpp"
#include "consts.hpp"
#include "hash.hpp"
#include "header.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// relocation
//
// RELA carries its addend; REL does not; amd64 and arm64 are RELA-only; i386 and armv7 are REL-only

namespace micron
{
namespace elf
{

struct module_t;

struct reloc_view {
  u64 offset = 0;      // r_offset, a vaddr relative to load_base
  u32 sym = 0;         // index into .dynsym; stn_undef means "no symbol"
  u32 type = 0;
  i64 addend = 0;      // authoritative only when rela is true
  bool rela = false;
};

using resolve_fn = void *(*)(void *user, const char *name, u32 sym_index);

struct reloc_ctx_t {
  u8 *load_base = nullptr;
  const dyn_info_t *d = nullptr;
  resolve_fn resolve = nullptr;
  void *user = nullptr;
  u64 tls_modid = 0;
  i64 tls_offset = 0;
};

// we'll distinguish a tolerable miss from a hard failure (thread_local et al)
enum class reloc_result : u8 {
  applied,           // written successfully
  skipped_weak,      // symbol unresolved but weak
  unresolved,        // non-weak symbol could not be resolved
  unsupported,       // relocation type not implemented
};

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// record -> view

template<fmt_class C>
inline reloc_view
reloc_view_of(const typename elf_traits<C>::rela &r) noexcept
{
  using tr = elf_traits<C>;
  reloc_view v;
  v.offset = static_cast<u64>(r.offset);
  v.sym = tr::r_sym(r.info);
  v.type = tr::r_type(r.info);
  v.addend = static_cast<i64>(static_cast<typename tr::sxwd>(r.addend));
  v.rela = true;
  return v;
}

template<fmt_class C>
inline reloc_view
reloc_view_of(const typename elf_traits<C>::rel &r) noexcept
{
  using tr = elf_traits<C>;
  reloc_view v;
  v.offset = static_cast<u64>(r.offset);
  v.sym = tr::r_sym(r.info);
  v.type = tr::r_type(r.info);
  v.addend = 0;      // implicit; the backend reads it out of the slot
  v.rela = false;
  return v;
}

};      // namespace elf
};      // namespace micron

#if defined(__micron_arch_amd64)
#include "arch/reloc_amd64.hpp"
#elif defined(__micron_arch_arm64)
#include "arch/reloc_arm64.hpp"
#elif defined(__micron_arch_x86)
#include "arch/reloc_i386.hpp"
#elif defined(__micron_arch_arm32)
#include "arch/reloc_arm32.hpp"
#else
#error "micron::elf has no relocation backend for this arch"
#endif

namespace micron
{
namespace elf
{

template<class T>
inline void
__write_reloc(u8 *p, T v) noexcept
{
  micron::bytecpy(p, &v, sizeof(T));
}

inline i64
__implicit_addend(const u8 *p, bool narrow = false) noexcept
{
  if ( narrow || native_class == fmt_class::elf32 ) {
    i32 a{};
    micron::bytecpy(&a, p, sizeof(a));
    return a;
  }
  i64 a{};
  micron::bytecpy(&a, p, sizeof(a));
  return a;
}

struct relocation_symbol {
  uintptr_t value;
  reloc_result status;
};

inline relocation_symbol
__resolve_for(const reloc_ctx_t &ctx, u32 si) noexcept
{
  if ( si == stn_undef ) return { 0, reloc_result::applied };
  const auto &s = ctx.d->symtab[si];
  const auto bind = elf_st_bind(s.info);
  const bool defined = s.shndx != shn_undef;
  const auto own
      = [&]() { return relocation_symbol{ __symbol_value(reinterpret_cast<uintptr_t>(ctx.load_base), s, true), reloc_result::applied }; };
  if ( defined && (bind == stb_local || elf_st_visibility(s.other) != stv_default) ) return own();
  if ( !defined && elf_st_visibility(s.other) != stv_default )
    return { 0, bind == stb_weak ? reloc_result::skipped_weak : reloc_result::unresolved };
  if ( ctx.resolve && ctx.d->strtab && (!ctx.d->strsz || s.name < ctx.d->strsz) ) {
    if ( void *v = ctx.resolve(ctx.user, ctx.d->strtab + s.name, si) ) return { reinterpret_cast<uintptr_t>(v), reloc_result::applied };
  }
  if ( defined ) return own();
  return { 0, bind == stb_weak ? reloc_result::skipped_weak : reloc_result::unresolved };
}

#if defined(__micron_arch_amd64)

// amd64 reloc
inline reloc_result
apply_reloc(const reloc_ctx_t &ctx, const reloc_view &r) noexcept
{
  const u32 type = r.type;
  if ( type == 0 ) return reloc_result::applied;
  const u32 si = r.sym;
  if ( !ctx.d ) return reloc_result::unresolved;
  if ( si != stn_undef && (!ctx.d->symtab || si >= ctx.d->symcount) ) return reloc_result::unresolved;
  if ( si != stn_undef && elf_st_type(ctx.d->symtab[si].info) == stt_tls && ctx.d->symtab[si].shndx == shn_undef )
    return reloc_result::unsupported;
  u8 *const p = ctx.load_base + r.offset;
  const i64 a = r.rela ? r.addend : __implicit_addend(p, type == r_x86_64_pc32 || type == r_x86_64_plt32);
  const u8 *const b = ctx.load_base;

  switch ( type ) {
  case r_x86_64_none:
    return reloc_result::applied;
  case r_x86_64_relative:
    __write_reloc<u64>(p, reinterpret_cast<u64>(b) + static_cast<u64>(a));
    return reloc_result::applied;
  case r_x86_64_irelative: {
    __write_reloc<u64>(p, __call_ifunc(reinterpret_cast<uintptr_t>(b) + static_cast<u64>(a)));
    return reloc_result::applied;
  }
  case r_x86_64_glob_dat:
  case r_x86_64_jump_slot:
  case r_x86_64_64: {
    const auto s = __resolve_for(ctx, si);
    if ( s.status == reloc_result::unresolved ) return s.status;
    __write_reloc<u64>(p, s.value + (type == r_x86_64_64 ? static_cast<u64>(a) : 0));
    return s.status;
  }
  case r_x86_64_pc32:
  case r_x86_64_plt32: {
    const auto s = __resolve_for(ctx, si);
    if ( s.status == reloc_result::unresolved ) return s.status;
    const u64 v = s.value + static_cast<u64>(a) - reinterpret_cast<u64>(p);
    if ( v + 0x80000000ull > 0xffffffffull ) return reloc_result::unsupported;
    __write_reloc<i32>(p, static_cast<i32>(v));
    return s.status;
  }
  case r_x86_64_dtpmod64:
    __write_reloc<u64>(p, ctx.tls_modid);
    return reloc_result::applied;
  case r_x86_64_dtpoff64:
    // NOTE: resolves the offset within THIS module's TLS block only
    __write_reloc<u64>(p, (si ? ctx.d->symtab[si].value : 0) + static_cast<u64>(a));
    return reloc_result::applied;
  case r_x86_64_tpoff64:
    // WARNING: static (initial-exec/local-exec) TLS is __NOT__ implemented
    return reloc_result::unsupported;
  case r_x86_64_copy:
    return reloc_result::unsupported;
  default:
    return reloc_result::unsupported;
  }
}

#elif defined(__micron_arch_arm64)

inline reloc_result
apply_reloc(const reloc_ctx_t &ctx, const reloc_view &r) noexcept
{
  const u32 type = r.type;
  if ( type == 0 || type == 256 ) return reloc_result::applied;
  const u32 si = r.sym;
  if ( !ctx.d ) return reloc_result::unresolved;
  if ( si != stn_undef && (!ctx.d->symtab || si >= ctx.d->symcount) ) return reloc_result::unresolved;
  if ( si != stn_undef && elf_st_type(ctx.d->symtab[si].info) == stt_tls && ctx.d->symtab[si].shndx == shn_undef )
    return reloc_result::unsupported;
  u8 *const p = ctx.load_base + r.offset;
  const i64 a = r.rela ? r.addend : type == r_aarch64_jump_slot ? 0 : __implicit_addend(p, type == r_aarch64_abs32);
  const u8 *const b = ctx.load_base;

  switch ( type ) {
  case r_aarch64_none:
    return reloc_result::applied;
  case r_aarch64_relative:
    __write_reloc<u64>(p, reinterpret_cast<u64>(b) + static_cast<u64>(a));
    return reloc_result::applied;
  case r_aarch64_irelative: {
    __write_reloc<u64>(p, __call_ifunc(reinterpret_cast<uintptr_t>(b) + static_cast<u64>(a)));
    return reloc_result::applied;
  }
  case r_aarch64_glob_dat:
  case r_aarch64_jump_slot:
  case r_aarch64_abs64: {
    const auto s = __resolve_for(ctx, si);
    if ( s.status == reloc_result::unresolved ) return s.status;
    __write_reloc<u64>(p, s.value + static_cast<u64>(a));
    return s.status;
  }
  case r_aarch64_abs32: {
    const auto s = __resolve_for(ctx, si);
    if ( s.status == reloc_result::unresolved ) return s.status;
    const auto v = s.value + static_cast<u64>(a);
    if ( v + 0x80000000ull > 0x17fffffffull ) return reloc_result::unsupported;
    __write_reloc<u32>(p, static_cast<u32>(v));
    return s.status;
  }
  case r_aarch64_tls_dtpmod:
    __write_reloc<u64>(p, ctx.tls_modid);
    return reloc_result::applied;
  case r_aarch64_tls_dtprel:
    __write_reloc<u64>(p, (si ? ctx.d->symtab[si].value : 0) + static_cast<u64>(a));
    return reloc_result::applied;
  case r_aarch64_tls_tprel:
    return reloc_result::unsupported;
  case r_aarch64_tlsdesc:
    return reloc_result::unsupported;
  case r_aarch64_copy:
    return reloc_result::unsupported;
  default:
    return reloc_result::unsupported;
  }
}

#elif defined(__micron_arch_x86)

// i386
inline reloc_result
apply_reloc(const reloc_ctx_t &ctx, const reloc_view &r) noexcept
{
  const u32 type = r.type;
  if ( type == 0 ) return reloc_result::applied;
  const u32 si = r.sym;
  if ( !ctx.d ) return reloc_result::unresolved;
  if ( si != stn_undef && (!ctx.d->symtab || si >= ctx.d->symcount) ) return reloc_result::unresolved;
  if ( si != stn_undef && elf_st_type(ctx.d->symtab[si].info) == stt_tls && ctx.d->symtab[si].shndx == shn_undef )
    return reloc_result::unsupported;
  u8 *const p = ctx.load_base + r.offset;
  const i64 a = r.rela ? r.addend : __implicit_addend(p);
  const u32 b = static_cast<u32>(reinterpret_cast<uintptr_t>(ctx.load_base));

  switch ( type ) {
  case r_386_none:
    return reloc_result::applied;
  case r_386_relative:
    __write_reloc<u32>(p, b + static_cast<u32>(a));
    return reloc_result::applied;
  case r_386_irelative: {
    using ifn = u32 (*)();
    ifn fn = reinterpret_cast<ifn>(static_cast<uintptr_t>(b + static_cast<u32>(a)));
    __write_reloc<u32>(p, fn());
    return reloc_result::applied;
  }
  case r_386_glob_dat:
  case r_386_jmp_slot: {
    // the addend is ignored for these two even in REL form
    const auto s = __resolve_for(ctx, si);
    if ( s.status == reloc_result::unresolved ) return s.status;
    __write_reloc<u32>(p, s.value);
    return s.status;
  }
  case r_386_32: {
    const auto s = __resolve_for(ctx, si);
    if ( s.status == reloc_result::unresolved ) return s.status;
    __write_reloc<u32>(p, s.value + static_cast<u32>(a));
    return s.status;
  }
  case r_386_pc32:
  case r_386_plt32: {
    const auto s = __resolve_for(ctx, si);
    if ( s.status == reloc_result::unresolved ) return s.status;
    const u32 sv = s.value;
    __write_reloc<u32>(p, sv + static_cast<u32>(a) - static_cast<u32>(reinterpret_cast<uintptr_t>(p)));
    return s.status;
  }
  case r_386_tls_dtpmod32:
    __write_reloc<u32>(p, static_cast<u32>(ctx.tls_modid));
    return reloc_result::applied;
  case r_386_tls_dtpoff32:
    __write_reloc<u32>(p, static_cast<u32>(si ? ctx.d->symtab[si].value : 0) + static_cast<u32>(a));
    return reloc_result::applied;
  case r_386_tls_tpoff:
  case r_386_tls_ie:
  case r_386_tls_gotie:
  case r_386_tls_le:
  case r_386_tls_tpoff32:
  case r_386_tls_ie_32:
  case r_386_tls_le_32:
  case r_386_tls_desc:
    return reloc_result::unsupported;
  case r_386_copy:
    return reloc_result::unsupported;
  default:
    return reloc_result::unsupported;
  }
}

#elif defined(__micron_arch_arm32)

// armv7-a
inline reloc_result
apply_reloc(const reloc_ctx_t &ctx, const reloc_view &r) noexcept
{
  const u32 type = r.type;
  if ( type == 0 ) return reloc_result::applied;
  const u32 si = r.sym;
  if ( !ctx.d ) return reloc_result::unresolved;
  if ( si != stn_undef && (!ctx.d->symtab || si >= ctx.d->symcount) ) return reloc_result::unresolved;
  if ( si != stn_undef && elf_st_type(ctx.d->symtab[si].info) == stt_tls && ctx.d->symtab[si].shndx == shn_undef )
    return reloc_result::unsupported;
  u8 *const p = ctx.load_base + r.offset;
  const i64 a = r.rela ? r.addend : __implicit_addend(p);
  const u32 b = static_cast<u32>(reinterpret_cast<uintptr_t>(ctx.load_base));

  switch ( type ) {
  case r_arm_none:
    return reloc_result::applied;
  case r_arm_relative:
    __write_reloc<u32>(p, b + static_cast<u32>(a));
    return reloc_result::applied;
  case r_arm_irelative: {
    __write_reloc<u32>(p, __call_ifunc(b + static_cast<u32>(a)));
    return reloc_result::applied;
  }
  case r_arm_glob_dat:
  case r_arm_jump_slot:
  case r_arm_abs32:
  case r_arm_target1:
  case r_arm_rel32: {
    const auto s = __resolve_for(ctx, si);
    if ( s.status == reloc_result::unresolved ) return s.status;
    const u32 thumb = si && elf_st_type(ctx.d->symtab[si].info) == stt_func ? s.value & 1u : 0;
    const auto place = reinterpret_cast<uintptr_t>(p);
    const u32 value = type == r_arm_rel32 && s.status == reloc_result::skipped_weak ? place : s.value;
    const u32 addend = type == r_arm_jump_slot && !r.rela ? 0 : static_cast<u32>(a);
    const u32 address = ((value - thumb) + addend) | thumb;
    __write_reloc<u32>(p, type == r_arm_rel32 ? address - place : address);
    return s.status;
  }
  case r_arm_tls_dtpmod32:
    __write_reloc<u32>(p, static_cast<u32>(ctx.tls_modid));
    return reloc_result::applied;
  case r_arm_tls_dtpoff32:
    __write_reloc<u32>(p, static_cast<u32>(si ? ctx.d->symtab[si].value : 0) + static_cast<u32>(a));
    return reloc_result::applied;
  case r_arm_tls_tpoff32:
  case r_arm_tls_ie32:
  case r_arm_tls_le32:
  case r_arm_tls_desc:
    return reloc_result::unsupported;
  case r_arm_copy:
    return reloc_result::unsupported;
  default:
    return reloc_result::unsupported;
  }
}

#endif

};      // namespace elf
};      // namespace micron
