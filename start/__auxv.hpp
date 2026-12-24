//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include <micron/memory/addr.hpp>      // micron::ptr_cast

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// Phase 4: RELOCATED FROM src/linux/elf/auxv.hpp INTO THE CRT.
//
// The auxiliary vector is how a userspace ELF image finds its own program headers, and parsing it
// is the crt's job, not the library's -- src/ no longer has a linux/ tree and a .ko or a bare-metal
// image has no auxv at all. start/__auxv.hpp's own header used to say "auxv code moved to
// micron/elf (micron 8)"; this moves it back, which is the right direction once the library stops
// being linux-only.
//
// The move is nearly free because this code was ALREADY fully self-declaring: it defines its own
// phdr_t and ehdr_t with the 32/64 fork intact (the fork matters -- CLAUDE.md warns that the
// library's own phdr_t is always the ELF64 record). All it borrowed from elf/ were PT_ and PF_
// constants, inlined below.
namespace micron::elf
{
constexpr static const u32 pt_load = 1;
constexpr static const u32 pf_r = 4;
constexpr static const u32 pt_tls = 7;
constexpr static const u32 pt_phdr = 6;
};      // namespace micron::elf

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// process auxv prims
//
//
// these are used to inspect the running image program headers (not of arbitrary elfs)

// the ELF header of the running image, handed by the linker
// WARNING: weak on purpose
// NOTE: src/bits/eh/find_fde.hpp and src/bits/eh/unwind_ehabi.hpp declare the same symbol without the weak; they are reachable only from
// start/eh_runtime.cpp, whose include closure does not contain this header
extern "C" const byte __ehdr_start[] __attribute__((weak, visibility("hidden")));

namespace micron
{

struct auxv_t {
  unsigned long a_type;
  unsigned long a_val;
};

// generic / sysv-abi
constexpr static const unsigned long at_null = 0;           // end of vector
constexpr static const unsigned long at_ignore = 1;         // entry should be ignored
constexpr static const unsigned long at_execfd = 2;         // file descriptor of program
constexpr static const unsigned long at_phdr = 3;           // base of program header table
constexpr static const unsigned long at_phent = 4;          // size of one phdr entry
constexpr static const unsigned long at_phnum = 5;          // count of phdr entries
constexpr static const unsigned long at_pagesz = 6;         // page size in bytes
constexpr static const unsigned long at_base = 7;           // base of dynamic linker (ld.so)
constexpr static const unsigned long at_flags = 8;          // process flags (always 0 on linux)
constexpr static const unsigned long at_entry = 9;          // program entry point (e_entry)
constexpr static const unsigned long at_notelf = 10;        // program is a.out (legacy non-zero)
constexpr static const unsigned long at_uid = 11;           // real user id
constexpr static const unsigned long at_euid = 12;          // effective user id
constexpr static const unsigned long at_gid = 13;           // real group id
constexpr static const unsigned long at_egid = 14;          // effective group id
constexpr static const unsigned long at_platform = 15;      // pointer to cpu-id string
constexpr static const unsigned long at_hwcap = 16;         // architecture cpu feature mask
constexpr static const unsigned long at_clktck = 17;        // ticks per second for times(2)

// 18..22 reserved by linux

constexpr static const unsigned long at_secure = 23;                 // AT_SECURE: setuid-ish exec
constexpr static const unsigned long at_base_platform = 24;          // pointer to real-cpu string
constexpr static const unsigned long at_random = 25;                 // pointer to 16 random bytes
constexpr static const unsigned long at_hwcap2 = 26;                 // extension of at_hwcap
constexpr static const unsigned long at_rseq_feature_size = 27;      // rseq supported feature size
constexpr static const unsigned long at_rseq_align = 28;             // rseq allocation alignment
constexpr static const unsigned long at_hwcap3 = 29;                 // extension #2 of at_hwcap
constexpr static const unsigned long at_hwcap4 = 30;                 // extension #3 of at_hwcap

constexpr static const unsigned long at_execfn = 31;      // pointer to argv[0] full path

// arch-specific (x86 / x86-64)
constexpr static const unsigned long at_sysinfo = 32;           // x86: vsyscall fast call entry
constexpr static const unsigned long at_sysinfo_ehdr = 33;      // base of vDSO ELF image

// cache geometry hints (powerpc / aarch64 publish these; x86 generally does not)
constexpr static const unsigned long at_l1i_cachesize = 40;
constexpr static const unsigned long at_l1i_cachegeometry = 41;
constexpr static const unsigned long at_l1d_cachesize = 42;
constexpr static const unsigned long at_l1d_cachegeometry = 43;
constexpr static const unsigned long at_l2_cachesize = 44;
constexpr static const unsigned long at_l2_cachegeometry = 45;
constexpr static const unsigned long at_l3_cachesize = 46;
constexpr static const unsigned long at_l3_cachegeometry = 47;

constexpr static const unsigned long at_minsigstksz = 51;      // minimum stack size for signal delivery

#if defined(__micron_arch_amd64) || (__SIZEOF_POINTER__ == 8)
struct phdr_t {
  u32 p_type;
  u32 p_flags;
  u64 p_offset;
  u64 p_vaddr;
  u64 p_paddr;
  u64 p_filesz;
  u64 p_memsz;
  u64 p_align;
};
#else
struct phdr_t {
  u32 p_type;
  u32 p_offset;
  u32 p_vaddr;
  u32 p_paddr;
  u32 p_filesz;
  u32 p_memsz;
  u32 p_flags;
  u32 p_align;
};
#endif

inline __attribute__((always_inline)) unsigned long
__auxv_lookup(const auxv_t *av, unsigned long type) noexcept
{
  for ( ; av->a_type != at_null; ++av ) {
    if ( av->a_type == type ) return av->a_val;
  }
  return 0;
}

template<typename T = void>
inline __attribute__((always_inline)) T *
__auxv_lookup_ptr(const auxv_t *av, unsigned long type) noexcept
{
  return reinterpret_cast<T *>(__auxv_lookup(av, type));
}

inline __attribute__((always_inline)) bool
__auxv_has(const auxv_t *av, unsigned long type) noexcept
{
  for ( ; av->a_type != at_null; ++av ) {
    if ( av->a_type == type ) return true;
  }
  return false;
}

struct tls_image {
  const byte *image;      // base of the .tdata template (ph->p_vaddr + bias)
  u64 filesz;             // bytes of initialised tdata
  u64 memsz;              // total tls block size (filesz + tbss)
  u64 align;              // p_align from PT_TLS (0 if no PT_TLS)
};

#if defined(__micron_arch_amd64) || (__SIZEOF_POINTER__ == 8)
struct ehdr_t {
  byte e_ident[16];
  u16 e_type;
  u16 e_machine;
  u32 e_version;
  u64 e_entry;
  u64 e_phoff;
  u64 e_shoff;
  u32 e_flags;
  u16 e_ehsize;
  u16 e_phentsize;
  u16 e_phnum;
  u16 e_shentsize;
  u16 e_shnum;
  u16 e_shstrndx;
};
#else
struct ehdr_t {
  byte e_ident[16];
  u16 e_type;
  u16 e_machine;
  u32 e_version;
  u32 e_entry;
  u32 e_phoff;
  u32 e_shoff;
  u32 e_flags;
  u16 e_ehsize;
  u16 e_phentsize;
  u16 e_phnum;
  u16 e_shentsize;
  u16 e_shnum;
  u16 e_shstrndx;
};
#endif

// true when the linker actually gave us a usable ELF header for the running image
inline bool
__ehdr_usable(void) noexcept
{
  if ( __ehdr_start == nullptr ) return false;
  const ehdr_t *eh = micron::ptr_cast<const ehdr_t *>(__ehdr_start);
  if ( eh->e_ident[0] != 0x7f or eh->e_ident[1] != 'E' or eh->e_ident[2] != 'L' or eh->e_ident[3] != 'F' ) return false;
  return eh->e_phoff >= sizeof(ehdr_t) && eh->e_phoff <= ~uintptr_t(0) - reinterpret_cast<uintptr_t>(eh)
         && eh->e_phentsize == sizeof(phdr_t) && eh->e_phnum != 0;
}

// A static PIE can have no PT_PHDR. Use the linker's header and its offset-zero PT_LOAD
// only when they describe this very table (a guest module's __ehdr_start can differ).
inline bool
__tls_from_phdrs(unsigned long phdr_addr, unsigned long phent, unsigned long phnum, tls_image &out) noexcept
{
  out = {};
  if ( !phdr_addr || phdr_addr % alignof(phdr_t) || phent != sizeof(phdr_t) || !phnum || phnum > 0xffff
       || phnum * phent > ~uintptr_t(0) - phdr_addr )
    return false;

  const auto *table = reinterpret_cast<const phdr_t *>(phdr_addr);
  const phdr_t *tls = nullptr;
  const phdr_t *phdr = nullptr;
  const phdr_t *first_load = nullptr;
  for ( usize i = 0; i < phnum; ++i ) {
    const auto &ph = table[i];
    if ( ph.p_type == elf::pt_tls ) {
      if ( tls ) return false;
      tls = &ph;
    }
    if ( ph.p_type == elf::pt_phdr ) phdr = &ph;
    if ( ph.p_type == elf::pt_load && !ph.p_offset && !first_load ) first_load = &ph;
  }
  if ( !tls ) return true;
  if ( tls->p_filesz > tls->p_memsz || (tls->p_align && (tls->p_align & (tls->p_align - 1))) ) return false;

  uintptr_t runtime_address = 0, linked = 0;
  if ( phdr ) {
    runtime_address = phdr_addr;
    linked = phdr->p_vaddr;
  } else if ( first_load && __ehdr_usable() ) {
    const auto *eh = micron::ptr_cast<const ehdr_t *>(__ehdr_start);
    if ( reinterpret_cast<uintptr_t>(eh) + eh->e_phoff == phdr_addr ) {
      runtime_address = reinterpret_cast<uintptr_t>(eh);
      linked = first_load->p_vaddr;
    }
  }

  uintptr_t address;
  if ( runtime_address >= linked ) {
    if ( __builtin_add_overflow(tls->p_vaddr, runtime_address - linked, &address) ) return false;
  } else if ( __builtin_sub_overflow(tls->p_vaddr, linked - runtime_address, &address) )
    return false;
  if ( tls->p_filesz ) {
    if ( !address || tls->p_filesz > ~uintptr_t(0) - address ) return false;
    // Only .tdata must be mapped. The .tbss tail may overlap another section in the executable.
    bool mapped = false;
    for ( usize i = 0; i < phnum; ++i ) {
      const auto &ph = table[i];
      if ( ph.p_type != elf::pt_load || !(ph.p_flags & elf::pf_r) || ph.p_vaddr > tls->p_vaddr || ph.p_filesz > ph.p_memsz ) continue;
      const auto offset = tls->p_vaddr - ph.p_vaddr;
      if ( offset <= ph.p_filesz && tls->p_filesz <= ph.p_filesz - offset ) {
        mapped = true;
        break;
      }
    }
    if ( !mapped ) return false;
  }
  out = { reinterpret_cast<const byte *>(address), tls->p_filesz, tls->p_memsz, tls->p_align };
  return true;
}

inline __attribute__((always_inline)) tls_image
find_tls_in_phdrs(unsigned long phdr_addr, unsigned long phent, unsigned long phnum) noexcept
{
  tls_image out{};
  __tls_from_phdrs(phdr_addr, phent, phnum, out);
  return out;
}

inline __attribute__((always_inline)) tls_image
__auxv_find_tls(const auxv_t *av) noexcept
{
  return find_tls_in_phdrs(__auxv_lookup(av, at_phdr), __auxv_lookup(av, at_phent), __auxv_lookup(av, at_phnum));
}

inline tls_image
find_tls_from_ehdr(void) noexcept
{
  if ( !__ehdr_usable() ) return {};
  const auto *eh = micron::ptr_cast<const ehdr_t *>(__ehdr_start);
  return find_tls_in_phdrs(reinterpret_cast<uintptr_t>(eh) + eh->e_phoff, eh->e_phentsize, eh->e_phnum);
}

};      // namespace micron
