//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../except.hpp"
#include "../../memory/cstring.hpp"
#include "../../memory/mman.hpp"
#include "../../memory/mmap_bits.hpp"
#include "../../string/format.hpp"
#include "../../string/sstring.hpp"
#include "../../syscall.hpp"

#include "../io/sys.hpp"
#include "../sysctl.hpp"
#include "../sys/fcntl.hpp"

#include "bits.hpp"
#include "consts.hpp"
#include "hash.hpp"
#include "header.hpp"


namespace micron
{
namespace elf
{

using uptr = uintptr_t;

constexpr inline usize host_max_modules = 256;

struct host_module_t {
  u8 *base = nullptr;      // load base (lowest mapped address for this path)
  usize span = 0;
  uptr anon_end = 0;      // contiguous readable anonymous tail after the vnode
  u64 bias = 0;            // symbol-value addend: base - first_load_vaddr
  const char *soname = nullptr;
  const char *auxiliary = nullptr;
  dyn_info_t dyn{};
  micron::sstring<384> path;      // vnode path
  bool exec = false;              // saw at least one executable mapping for this path
  bool valid = false;
};

inline bool
__host_in_span(const host_module_t &m, uptr p, usize n) noexcept
{
  const uptr lo = reinterpret_cast<uptr>(m.base);
  const uptr hi = lo + static_cast<uptr>(m.span);
  if ( p < lo || p > hi ) return false;
  return n <= static_cast<usize>(hi - p);
}

inline host_module_t __host_modules[host_max_modules] = {};
inline usize __host_module_count = 0;
inline bool __host_initialized = false;


inline const char *
__path_basename(const char *p) noexcept
{
  const usize n = micron::strlen(p);
  for ( usize i = n; i-- > 0; ) {
    if ( p[i] == '/' ) return p + i + 1;
  }
  return p;
}

inline void
__build_host_dyn(host_module_t &m)
{
  // a loaded module always has an executable mapping
  if ( !m.exec ) return;
  if ( m.span < sizeof(nehdr_t) ) return;

  volatile const u8 *probe = m.base;
  const u8 b0 = probe[0];
  if ( b0 != mag0 ) return;
  const u8 b1 = probe[1];
  if ( b1 != mag1 ) return;
  const u8 b2 = probe[2];
  if ( b2 != mag2 ) return;
  const u8 b3 = probe[3];
  if ( b3 != mag3 ) return;

  const nehdr_t *eh = micron::ptr_cast<const nehdr_t *>(m.base);
  if ( eh->ident[ei_class] != native_traits::ident_class ) return;
  // WARNING: a class check alone is not enough; amd64 and an aarch64 object are both ELFCLASS64 with the same header layout
  if ( expected_machine != 0 && eh->machine != expected_machine ) return;
  if ( eh->ident[ei_data] != (native_data == fmt_data::msb ? elfdata2msb : elfdata2lsb) ) return;
  if ( eh->type != et_dyn && eh->type != et_exec ) return;      // not a loadable image
  if ( eh->phnum == 0 || eh->phnum > 256 ) return;              // sanity bound on the phdr table

  const uptr phdr_at = reinterpret_cast<uptr>(m.base) + static_cast<uptr>(eh->phoff);
  if ( !__host_in_span(m, phdr_at, static_cast<usize>(eh->phnum) * sizeof(nphdr_t)) ) return;

  const nphdr_t *phdrs = reinterpret_cast<const nphdr_t *>(phdr_at);
  const nphdr_t *dyn_ph = nullptr;
  uptr first_load_vaddr = ~uptr(0);
  for ( half i = 0; i < eh->phnum; ++i ) {
    if ( phdrs[i].type == pt_load && static_cast<uptr>(phdrs[i].vaddr) < first_load_vaddr ) {
      first_load_vaddr = static_cast<uptr>(phdrs[i].vaddr);
    }
    if ( phdrs[i].type == pt_dynamic ) dyn_ph = &phdrs[i];
  }
  if ( !dyn_ph || first_load_vaddr == ~uptr(0) ) return;

  const uptr base_u = reinterpret_cast<uptr>(m.base);
  const uptr bias = base_u - first_load_vaddr;
  m.bias = static_cast<u64>(bias);      // store for host_resolve_sym (ET_EXEC / nonzero-vaddr modules need it)

  const uptr dyn_at = bias + static_cast<uptr>(dyn_ph->vaddr);
  // FreeBSD can copy the final partial file page into an anonymous mapping,
  // including the executable's .dynamic. Only admit bytes inside PT_LOAD.
  if ( m.anon_end > base_u + m.span ) {
    for ( half i = 0; i < eh->phnum; ++i ) {
      if ( phdrs[i].type != pt_load ) continue;
      const uptr at = bias + phdrs[i].vaddr;
      if ( at < base_u || at >= m.anon_end ) continue;
      const uptr avail = m.anon_end - at;
      const uptr end = at + (phdrs[i].memsz < avail ? phdrs[i].memsz : avail);
      if ( end > base_u + m.span ) m.span = end - base_u;
    }
  }
  if ( !__host_in_span(m, dyn_at, sizeof(ndyn_t)) ) return;

  const ndyn_t *dyn = reinterpret_cast<const ndyn_t *>(dyn_at);
  const uptr span_end = reinterpret_cast<uptr>(m.base) + static_cast<uptr>(m.span);
  auto in_dyn = [&](const ndyn_t *d) { return reinterpret_cast<uptr>(d) + sizeof(ndyn_t) <= span_end; };

  auto resolve = [&](u64 v) -> uptr {
    const uptr uv = static_cast<uptr>(v);
    return uv >= base_u ? uv : (bias + uv);
  };

  for ( const ndyn_t *d = dyn; in_dyn(d) && d->tag != dt_null; ++d ) {
    if ( d->tag == dt_strtab ) {
      const uptr at = resolve(d->un.ptr);
      if ( __host_in_span(m, at, 1) ) m.dyn.strtab = reinterpret_cast<const char *>(at);
    } else if ( d->tag == dt_strsz )
      m.dyn.strsz = d->un.val;
  }

  if ( !m.dyn.strtab ) return;
  // clamp DT_STRSZ to what is actually mapped so a name offset can never leave the image
  {
    const uptr st = reinterpret_cast<uptr>(m.dyn.strtab);
    const u64 avail = static_cast<u64>(span_end - st);
    if ( m.dyn.strsz > avail ) m.dyn.strsz = avail;
  }

  for ( const ndyn_t *d = dyn; in_dyn(d) && d->tag != dt_null; ++d ) {
    const uptr at = resolve(d->un.ptr);
    switch ( d->tag ) {
    case dt_symtab:
      if ( __host_in_span(m, at, sizeof(nsym_t)) ) m.dyn.symtab = reinterpret_cast<const nsym_t *>(at);
      break;
    case dt_hash:
      if ( __host_in_span(m, at, 2 * sizeof(word)) ) m.dyn.hash = reinterpret_cast<const word *>(at);
      break;
    case dt_gnu_hash:
      if ( __host_in_span(m, at, 4 * sizeof(word)) ) m.dyn.gnu_hash = reinterpret_cast<const word *>(at);
      break;
    case dt_versym:
      if ( __host_in_span(m, at, sizeof(half)) ) m.dyn.versym = reinterpret_cast<const half *>(at);
      break;
    case dt_syment:
      m.dyn.syment = d->un.val;
      break;
    case dt_auxiliary:
      if ( d->un.val < m.dyn.strsz ) {
        const auto *name = m.dyn.strtab + d->un.val;
        for ( u64 i = d->un.val; i < m.dyn.strsz; ++i ) {
          if ( m.dyn.strtab[i] ) continue;
          m.auxiliary = name;
          break;
        }
      }
      break;
    case dt_soname:
      if ( d->un.val < m.dyn.strsz ) {
        m.dyn.soname = m.dyn.strtab + d->un.val;
        m.soname = m.dyn.soname;
      }
      break;
    default:
      break;
    }
  }
  m.dyn.symcount = count_dynsyms(m.dyn);
  m.valid = m.dyn.symtab && (m.dyn.hash || m.dyn.gnu_hash);
}

inline void
init_host_modules()
{
  if ( __host_initialized ) return;

  host_module_t *prev = nullptr;
  const auto status = posix::__vm_map([&](const posix::vm_entry &ln, const char *path, usize length) {
    if ( !(ln.protection & 1) || ln.end <= ln.start ) return;
    if ( !length && prev && prev->anon_end == ln.start ) {
      prev->anon_end = ln.end;
      return;
    }
    if ( path[0] != '/' || length >= 384 ) return;
    host_module_t *existing = nullptr;
    for ( usize k = 0; k < __host_module_count; ++k ) {
      if ( __host_modules[k].path == path ) {
        existing = &__host_modules[k];
        break;
      }
    }
    // a module spans several lines (r--p / r-xp / rw-p); union them so span covers the whole image
    if ( existing ) {
      const uptr lo = reinterpret_cast<uptr>(existing->base);
      const uptr hi = lo + static_cast<uptr>(existing->span);
      const uptr nlo = static_cast<uptr>(ln.start) < lo ? static_cast<uptr>(ln.start) : lo;
      const uptr nhi = static_cast<uptr>(ln.end) > hi ? static_cast<uptr>(ln.end) : hi;
      existing->base = reinterpret_cast<u8 *>(nlo);
      prev = existing;
      prev->anon_end = nhi;
      existing->span = static_cast<usize>(nhi - nlo);
      existing->exec = existing->exec || (ln.protection & 4);
      return;
    }
    if ( __host_module_count >= host_max_modules ) return;

    host_module_t &m = __host_modules[__host_module_count++];
    prev = &m;
    prev->anon_end = ln.end;
    m.base = reinterpret_cast<u8 *>(static_cast<uptr>(ln.start));
    m.span = static_cast<usize>(ln.end - ln.start);
    m.exec = (ln.protection & 4);
    m.path = path;
  });
  if ( status < 0 ) return;

  for ( usize k = 0; k < __host_module_count; ++k ) {
    __build_host_dyn(__host_modules[k]);
  }
  __host_initialized = true;      // publish only after the table is fully built (was set too early -> empty-table race)
}

inline const host_module_t *
host_find(const char *name)
{
  if ( !__host_initialized ) init_host_modules();
  if ( !name || !*name ) return nullptr;
  for ( usize k = 0; k < __host_module_count; ++k ) {
    const host_module_t &m = __host_modules[k];
    if ( !m.valid ) continue;
    if ( m.soname && micron::strcmp(m.soname, name) == 0 ) return &m;
    if ( micron::strcmp(__path_basename(m.path.c_str()), name) == 0 ) return &m;
  }
  return nullptr;
}

inline void *
host_symbol(const host_module_t &m, const char *name)
{
  const auto *s = lookup_sym(m.dyn, name);
  if ( !s || s->shndx == shn_undef ) return nullptr;
  // FreeBSD libc advertises syscall symbols through a DT_AUXILIARY filter.
  // Its exported placeholder addresses are not the functions in libsys.
  const host_module_t *provider = &m;
  if ( m.auxiliary ) {
    if ( const auto *aux = host_find(m.auxiliary) ) {
      if ( const auto *symbol = lookup_sym(aux->dyn, name); symbol && symbol->shndx != shn_undef ) {
        s = symbol;
        provider = aux;
      }
    }
  }
  auto *addr = reinterpret_cast<void *>(static_cast<uptr>(provider->bias) + static_cast<uptr>(s->value));
  if ( elf_st_type(s->info) == stt_gnu_ifunc ) {
    using resolver = void *(*)();
    return reinterpret_cast<resolver>(addr)();
  }
  return addr;
}

inline void *
host_resolve_sym(const char *name)
{
  if ( !__host_initialized ) init_host_modules();
  for ( usize k = 0; k < __host_module_count; ++k ) {
    const host_module_t &m = __host_modules[k];
    if ( !m.valid ) continue;
    if ( void *addr = host_symbol(m, name) ) return addr;
  }
  return nullptr;
}

inline usize
host_count() noexcept
{
  if ( !__host_initialized ) init_host_modules();
  return __host_module_count;
}

inline void
invalidate_host_modules() noexcept
{
  for ( usize k = 0; k < __host_module_count; ++k ) __host_modules[k] = host_module_t{};
  __host_module_count = 0;
  __host_initialized = false;
}

};      // namespace elf
};      // namespace micron
