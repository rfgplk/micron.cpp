//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../bits/__abc_mt.hpp"      // autofires MICRON_ABC_MT; must precede abcmalloc

#include "../../../atomic/atomic.hpp"
#include "../../../bits/__arch.hpp"
#include "../../../memory/mman.hpp"
#include "../../../types.hpp"

#include "../../../attach/landlord.hpp"

#include "../../elf/auxval.hpp"

#include "../../io/sys.hpp"
#include "__tls_frame.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// thread local storage

namespace micron
{

struct __tls_template_t {
  const byte *image = nullptr;      // .tdata source
  u64 filesz = 0;                   // initialised bytes to copy
  u64 memsz = 0;                    // total tls size (filesz + tbss)
  u64 align = 0;                    // PT_TLS p_align
  usize pagesz = 4096;
  bool valid = false;
};

inline constinit __tls_template_t __micron_tls_template{};

inline constinit atomic_token<u32> __micron_tls_template_state{ 0 };
inline constexpr u32 __tls_tmpl_uninit = 0;
inline constexpr u32 __tls_tmpl_capturing = 1;
inline constexpr u32 __tls_tmpl_ready = 2;

#if defined(__micron_arch_amd64)
inline constexpr int __micron_arch_set_fs = 0x1002;
#endif

inline byte *
__tls_raw_mmap(usize bytes) noexcept
{
  byte *p = micron::bytemap(bytes);
  return micron::mmap_failed(p) ? nullptr : p;
}

inline bool
__tls_capture_from_auxv() noexcept
{
#if defined(MICRON_TLS_NO_PROC)
  return false;
#else
  const auto phdr_addr = getauxval(at_phdr), phent = getauxval(at_phent);
  const auto phnum = getauxval(at_phnum), pagesz = getauxval(at_pagesz);
  tls_image img{};
  if ( !__tls_from_phdrs(phdr_addr, phent, phnum, img) || !__tls_frame_layout(img.image, img.filesz, img.memsz, img.align, pagesz).alloc )
    return false;
  __micron_tls_template
      = __tls_template_t{ img.image, img.filesz, img.memsz, img.align ? img.align : __micron_tls_min_align, pagesz ? pagesz : 4096, true };
  return true;
#endif
}

inline bool
__tls_capture_from_ehdr() noexcept
{
  if ( !__ehdr_usable() ) return false;
  const auto *eh = micron::ptr_cast<const ehdr_t *>(__ehdr_start);
  tls_image img{};
  if ( !__tls_from_phdrs(reinterpret_cast<uintptr_t>(eh) + eh->e_phoff, eh->e_phentsize, eh->e_phnum, img)
       || !__tls_frame_layout(img.image, img.filesz, img.memsz, img.align, 4096).alloc )
    return false;
  __micron_tls_template = __tls_template_t{ img.image, img.filesz, img.memsz, img.align ? img.align : __micron_tls_min_align, 4096, true };
  return true;
}

// called by start/__tls in freestanding mode)
inline void
__tls_capture_template(const byte *image, u64 filesz, u64 memsz, u64 align, usize pagesz) noexcept
{
  if ( !__tls_frame_layout(image, filesz, memsz, align, pagesz).alloc ) return;
  __micron_tls_template = __tls_template_t{ image, filesz, memsz, align ? align : __micron_tls_min_align, pagesz ? pagesz : 4096, true };
  atom::store(__micron_tls_template_state.ptr(), __tls_tmpl_ready, static_cast<int>(memory_order_release));
}

inline bool
__tls_ensure_template() noexcept
{
  if ( atom::load(__micron_tls_template_state.ptr(), static_cast<int>(memory_order_acquire)) == __tls_tmpl_ready ) return true;
  u32 expected = __tls_tmpl_uninit;
  if ( __micron_tls_template_state.compare_exchange_strong(expected, __tls_tmpl_capturing, memory_order_acq_rel, memory_order_acquire) ) {
#if defined(MICRON_ATTACH_MODULE)
    const bool ok = __micron_tls_template.valid ? true : (__tls_capture_from_auxv() or __tls_capture_from_ehdr());
#else
    const bool ok = __micron_tls_template.valid ? true : (__tls_capture_from_ehdr() or __tls_capture_from_auxv());
#endif
    atom::store(__micron_tls_template_state.ptr(), ok ? __tls_tmpl_ready : __tls_tmpl_uninit, static_cast<int>(memory_order_release));
    return ok;
  }
  while ( atom::load(__micron_tls_template_state.ptr(), static_cast<int>(memory_order_acquire)) == __tls_tmpl_capturing ) {
  }
  return atom::load(__micron_tls_template_state.ptr(), static_cast<int>(memory_order_acquire)) == __tls_tmpl_ready;
}

#if defined(MICRON_ENABLE_ATTACH)
inline bool
__attach_host_tls_init() noexcept
{
  if constexpr ( __micron_tls_surplus == 0 ) {
    return false;
  } else {
    if ( __attach_host_tls_ready() ) return true;
    if ( !__tls_ensure_template() ) return false;
    byte *tp = __attach_read_tp();
    if ( tp == nullptr ) return false;
    const i64 surplus_tpoff = __attach_surplus_offset(tp);
    const __tls_template_t &t = __micron_tls_template;
    const auto layout = __tls_frame_layout(t.image, t.filesz, t.memsz, t.align, t.pagesz);
    if ( !layout.alloc ) return false;
    const i64 first = static_cast<i64>(layout.image_offset) - static_cast<i64>(layout.tp_offset);
    if ( surplus_tpoff < first || layout.block < __micron_tls_surplus
         || static_cast<u64>(surplus_tpoff - first) > layout.block - __micron_tls_surplus )
      return false;
    return __attach_host_tls_record(surplus_tpoff, layout.block);
  }
}

#if !defined(__micron_freestanding)
// pthread owns the mapping. Only the guest slots participate in the host registry.
inline byte *
__attach_pthread_base() noexcept
{
  return reinterpret_cast<byte *>(reinterpret_cast<uintptr_t>(__attach_current_surplus_base()) - __attach_surplus_base_off());
}
#endif
#endif

// this doesnt install the TP (CLONE_SETTLS in clone3 will)
inline __tls_frame
__tls_make_frame(const byte *image, u64 filesz, u64 memsz, u64 align, usize page_sz) noexcept
{
  return __tls_build_frame<__tls_raw_mmap>(image, filesz, memsz, align, page_sz);
}

inline __tls_frame
__tls_make_frame_cached() noexcept
{
  if ( !__tls_ensure_template() ) return __tls_frame{};
  const __tls_template_t &t = __micron_tls_template;
  return __tls_make_frame(t.image, t.filesz, t.memsz, t.align, t.pagesz);
}

// NOTE: if under -fstack-protector-strong the child needs a valid stack canary at %fs:0x28
// (and pointer guard at 0x30) or it faults on the first guarded epilogue
inline void
__tls_seed_tcb_from_current([[maybe_unused]] const __tls_frame &f) noexcept
{
#if defined(__micron_arch_amd64)
  if ( !f.tp ) return;
  unsigned long guard = 0, pguard = 0;
  asm volatile("movq %%fs:0x28, %0" : "=r"(guard));
  asm volatile("movq %%fs:0x30, %0" : "=r"(pguard));
  *reinterpret_cast<unsigned long *>(f.tp + 0x28) = guard;
  *reinterpret_cast<unsigned long *>(f.tp + 0x30) = pguard;
#elif defined(__micron_arch_x86)
  if ( !f.tp ) return;
  unsigned long guard = 0, pguard = 0;
  asm volatile("movl %%gs:0x14, %0" : "=r"(guard));      // i386 glibc stack guard
  asm volatile("movl %%gs:0x18, %0" : "=r"(pguard));
  *reinterpret_cast<unsigned long *>(f.tp + 0x14) = guard;
  *reinterpret_cast<unsigned long *>(f.tp + 0x18) = pguard;
#endif
}

inline __tls_frame
__tls_make_child_frame() noexcept
{
#if defined(MICRON_ENABLE_ATTACH)
  if constexpr ( __micron_tls_surplus != 0 )
    if ( !__attach_host_tls_init() ) return {};
#endif
  __tls_frame f = __tls_make_frame_cached();
  if ( f.base ) {
    __tls_seed_tcb_from_current(f);
#if defined(__micron_attach_capable)
    if ( __attach_host_tls_ready() && (f.size < __micron_tls_surplus || __attach_surplus_base_off() > f.size - __micron_tls_surplus) ) {
      micron::munmap(micron::ptr_cast<addr_t *>(f.base), f.size);
      return {};
    }
    // WARNING: join the registry before seeding, never after
    __attach_frame_register(f.base);
    // seed every attached guest's thread_locals into this frame's surplus
    __attach_copy_registered_tdata(f.base);
#endif
  }
  return f;
}

inline void
__tls_free_frame(const __tls_frame &f) noexcept
{
  if ( !f.base ) return;
#if defined(__micron_attach_capable)
  // leave the registry before the pages go away, so no assign() walk can write into them
  __attach_frame_unregister(f.base);
#endif
  micron::munmap(micron::ptr_cast<addr_t *>(f.base), f.size);
}

#if defined(__micron_attach_capable)
inline int
__attach_make_child_frame(__tls_frame *out) noexcept
{
  if ( !out ) return -1;
  __tls_frame frame = __tls_make_child_frame();
  if ( frame.base == nullptr ) return -1;
  *out = frame;
  return 0;
}

inline void
__attach_free_frame(const __tls_frame *f) noexcept
{
  if ( f ) __tls_free_frame(*f);
}
#endif

};      // namespace micron

#if defined(__micron_freestanding)
// extern "C" + inline -> vague (comdat) linkjage
extern "C" __attribute__((used)) inline void
__micron_tls_publish_template(const byte *image, u64 filesz, u64 memsz, u64 align, usize pagesz) noexcept
{
  micron::__tls_capture_template(image, filesz, memsz, align, pagesz);
}
#endif
