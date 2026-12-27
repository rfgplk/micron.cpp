//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../bits/__arch.hpp"
#include "../../../types.hpp"

namespace micron
{

// The CRT cannot include the micthread allocator or rely on TLS until it installs the TP.
struct __tls_frame {
  byte *base = nullptr;
  usize size = 0;
  byte *tp = nullptr;
  u64 image_size = 0;
};

inline constexpr usize __micron_tls_default_pagesz = 4096;
inline constexpr usize __micron_tls_min_align = 16;
inline constexpr usize __micron_tcb_sz = 64;
inline constexpr usize __arm_tcbhead_sz = 8;
inline constexpr usize __arm64_tcbhead_sz = 16;

inline __attribute__((always_inline)) constexpr u64
__tls_round_up(u64 v, u64 a) noexcept
{
  return (v + (a - 1)) & ~(a - 1);
}

struct __tls_layout {
  usize alloc;
  usize block;
  usize tp_offset;
  usize image_offset;
};

inline __tls_layout
__tls_frame_layout(const byte *image, u64 filesz, u64 memsz, u64 align, usize page_sz) noexcept
{
  if ( !page_sz ) page_sz = __micron_tls_default_pagesz;
  if ( !align ) align = __micron_tls_min_align;
  if ( page_sz < __micron_tls_default_pagesz || (page_sz & (page_sz - 1)) || align > page_sz || (align & (align - 1)) ) return {};
  constexpr usize max = ~usize(0);
  if ( filesz > memsz || (filesz && !image) || filesz > max - reinterpret_cast<uintptr_t>(image) ) return {};
  if ( memsz > max - (align - 1) ) return {};
  const usize block = static_cast<usize>(__tls_round_up(memsz, align));
#if defined(__micron_arch_x86_any)
  // Variant II. The linker fixes the image at TP - block. Put any extra TCB alignment *before* it.
  if ( block > max - (__micron_tls_min_align - 1) ) return {};
  const usize tp_offset = static_cast<usize>(__tls_round_up(block, __micron_tls_min_align));
  const usize image_offset = tp_offset - block;
  usize used;
  if ( __builtin_add_overflow(tp_offset, __micron_tcb_sz, &used) ) return {};
#elif defined(__micron_arch_riscv64)
  // NOTE: riscv local exec tls starts at the thread pointer
  constexpr usize tp_offset = 0;
  constexpr usize image_offset = 0;
  const usize used = block ? block : __micron_tls_min_align;
#elif defined(__micron_arch_arm_any)
  // Variant I. The image follows the two-word header at a multiple of PT_TLS.p_align.
  constexpr usize head = sizeof(void *) == 8 ? __arm64_tcbhead_sz : __arm_tcbhead_sz;
  constexpr usize tp_offset = 0;
  const usize image_offset = static_cast<usize>(__tls_round_up(head, align));
  usize used;
  if ( __builtin_add_overflow(image_offset, block, &used) ) return {};
#else
#error "micron: missing TLS layout for this architecture"
#endif
  if ( used > max - (page_sz - 1) ) return {};
  return { static_cast<usize>(__tls_round_up(used, page_sz)), block, tp_offset, image_offset };
}

template<auto Map>
inline __tls_frame
__tls_build_frame(const byte *image, u64 filesz, u64 memsz, u64 align, usize page_sz) noexcept
{
  const auto layout = __tls_frame_layout(image, filesz, memsz, align, page_sz);
  if ( !layout.alloc ) return {};
  byte *base = Map(layout.alloc);
  if ( !base ) return {};
  byte *tp = base + layout.tp_offset;
  byte *dst = base + layout.image_offset;
  // Anonymous pages already supply .tbss. Only the initialized bytes come from the image.
  for ( usize i = 0; i < filesz; ++i ) dst[i] = image[i];
#if defined(__micron_arch_x86_any)
  *reinterpret_cast<void **>(tp) = tp;
#endif
  return { base, layout.alloc, tp, layout.block };
}

};      // namespace micron
