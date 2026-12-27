//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include <micron/bits/__arch.hpp>
#include <micron/exit.hpp>
#include <micron/linux/sys/micthread/__tls_frame.hpp>
#include <micron/syscall.hpp>
#include <micron/types.hpp>

#include <micron/attach/surplus.hpp>

#include "__auxv.hpp"

// The user TU owns the worker template. Publish it only after the main TP is installed.
extern "C" __attribute__((weak)) void __micron_tls_publish_template(const byte *image, u64 filesz, u64 memsz, u64 align,
                                                                    usize pagesz) noexcept;

namespace micron
{

#if defined(__micron_arch_amd64)
constexpr static const int __arch_set_fs = 0x1002;      // ARCH_SET_FS
constexpr static const int __arch_get_fs = 0x1003;      // ARCH_GET_FS
#endif

#if defined(__micron_arch_x86)
// i386 GDT TLS via set_thread_area(2)
// flags = seg_32bit(b0) | limit_in_pages(b4) | useable(b6) = 0x51
constexpr static const unsigned int __i386_tls_desc_flags = 0x51u;

struct __i386_user_desc {
  unsigned int entry_number;
  unsigned int base_addr;
  unsigned int limit;
  unsigned int flags;
};
#endif

constexpr static const int __tls_prot_rw = 0x1 | 0x2;          // PROT_READ | PROT_WRITE
constexpr static const int __tls_map_flags = 0x02 | 0x20;      // MAP_PRIVATE | MAP_ANONYMOUS
constexpr static const long __tls_mmap_fd = -1;                // unused with anonymous mappings

inline constinit __tls_frame __micron_main_tls{};

inline __attribute__((always_inline)) byte *
__tls_mmap(usize bytes) noexcept
{
#if defined(__micron_arch_arm32) || defined(__micron_arch_x86)
  const long ret = micron::syscall(SYS_mmap2, 0UL, bytes, __tls_prot_rw, __tls_map_flags, __tls_mmap_fd, 0L);
#else
  const long ret = micron::syscall(SYS_mmap, 0UL, bytes, __tls_prot_rw, __tls_map_flags, __tls_mmap_fd, 0L);
#endif
  if ( micron::syscall_failed(ret) ) return nullptr;
  return reinterpret_cast<byte *>(ret);
}

inline void
__tls_init([[maybe_unused]] const auxv_t *auxv) noexcept
{
#if defined(__micron_freestanding)
  tls_image img{};
  if ( !auxv || !__tls_from_phdrs(__auxv_lookup(auxv, at_phdr), __auxv_lookup(auxv, at_phent), __auxv_lookup(auxv, at_phnum), img) )
    micron::sys_exit(127);
  usize page_sz = __auxv_lookup(auxv, at_pagesz);
  if ( !page_sz ) page_sz = __micron_tls_default_pagesz;
  const u64 align = img.align ? img.align : __micron_tls_min_align;
#if defined(MICRON_USE_LOADER_TLS)
#if defined(MICRON_ENABLE_ATTACH)
#error "micron: attach requires a micron-owned main thread TLS frame"
#endif
  // NOTE: a dynamic interpreter has already initialized the executable and shared library tls
  if ( __auxv_lookup(auxv, at_base) ) {
    if ( __micron_tls_publish_template ) __micron_tls_publish_template(img.image, img.filesz, img.memsz, align, page_sz);
    return;
  }
#endif
  const auto frame = __tls_build_frame<__tls_mmap>(img.image, img.filesz, img.memsz, align, page_sz);
  if ( !frame.base ) micron::sys_exit(127);
  byte *tp = frame.tp;

#if defined(__micron_arch_amd64)
  if ( micron::syscall_failed(micron::syscall(SYS_arch_prctl, __arch_set_fs, tp)) ) micron::sys_exit(127);
#elif defined(__micron_arch_arm32)
  if ( micron::syscall_failed(micron::syscall(SYS_arm_set_tls, tp)) ) micron::sys_exit(127);
#elif defined(__micron_arch_arm64)
  asm volatile("msr tpidr_el0, %0" : : "r"(tp) : "memory");
#elif defined(__micron_arch_x86)
  __i386_user_desc desc{ 0xffffffffu, static_cast<unsigned int>(reinterpret_cast<uintptr_t>(tp)), 0xfffffu, __i386_tls_desc_flags };
  if ( micron::syscall_failed(micron::syscall(SYS_set_thread_area, &desc)) ) micron::sys_exit(127);
  const unsigned int gs_sel = (desc.entry_number << 3) | 3u;
  asm volatile("movw %w0, %%gs" : : "q"(gs_sel) : "memory");
#else
#error "micron: missing main-thread TLS setup for this architecture"
#endif

#if defined(MICRON_ENABLE_ATTACH)
  // Taking the address of the host surplus requires the installed TP.
  if constexpr ( __micron_tls_surplus != 0 ) {
    if ( !__attach_host_tls_record(__attach_surplus_offset(tp), frame.image_size) ) micron::sys_exit(127);
    if ( frame.size < __micron_tls_surplus || __attach_surplus_base_off() > frame.size - __micron_tls_surplus ) micron::sys_exit(127);
    __attach_frame_register(frame.base);
  }
#endif
  __micron_main_tls = frame;
  if ( __micron_tls_publish_template ) __micron_tls_publish_template(img.image, img.filesz, img.memsz, align, page_sz);
#endif
}

inline void
__tls_destroy() noexcept
{
#if defined(__micron_freestanding)
  if ( !__micron_main_tls.base ) return;
#if defined(__micron_arch_amd64)
  if ( micron::syscall_failed(micron::syscall(SYS_arch_prctl, __arch_set_fs, 0UL)) ) return;
#elif defined(__micron_arch_arm32)
  if ( micron::syscall_failed(micron::syscall(SYS_arm_set_tls, 0UL)) ) return;
#elif defined(__micron_arch_arm64)
  asm volatile("msr tpidr_el0, xzr" : : : "memory");
#elif defined(__micron_arch_x86)
  // Linux recognises an empty user_desc by read_exec_only | seg_not_present.
  // Clearing %gs alone would leave the GDT slot allocated across a restart.
  unsigned short selector;
  asm volatile("movw %%gs, %0" : "=r"(selector));
  __i386_user_desc empty{ static_cast<unsigned int>(selector >> 3), 0, 0, 0x28u };
  if ( micron::syscall_failed(micron::syscall(SYS_set_thread_area, &empty)) ) return;
  asm volatile("movw %w0, %%gs" : : "q"(0u) : "memory");
#else
#error "micron: missing main-thread TLS teardown for this architecture"
#endif
  __attach_frame_unregister(__micron_main_tls.base);
  if ( !micron::syscall_failed(micron::syscall(SYS_munmap, __micron_main_tls.base, __micron_main_tls.size)) ) __micron_main_tls = {};
#endif
}

};      // namespace micron
