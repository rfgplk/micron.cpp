//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include <micron/bits/__arch.hpp>
#include <micron/memory/stack.hpp>
#include <micron/syscall.hpp>
#include <micron/types.hpp>

#include "__auxv.hpp"

namespace micron
{

// Estimate the main stack's growth range. RLIMIT_STACK is a limit, not a mapped length.
inline void
__stack_init([[maybe_unused]] const auxv_t *auxv) noexcept
{
#if defined(__micron_freestanding)
  constexpr int __rlimit_stack = 3;
  constexpr u64 __rlim64_infinity = 0x7fffffffffffffffULL;

  if ( !auxv ) return;
  uintptr_t pg = __auxv_lookup(auxv, at_pagesz);
  if ( !pg || (pg & (pg - 1)) ) pg = 4096;

  const uintptr_t hi = __auxv_lookup(auxv, at_usrstackbase);
  if ( !hi ) return;

  struct __rl64 {
    u64 cur;
    u64 max;
  } rl{ 0, 0 };

  usize size = static_cast<usize>(default_stack_size);
  const long pr = micron::syscall(SYS_getrlimit, __rlimit_stack, &rl);
  if ( !micron::syscall_failed(pr) ) {
    const u64 cur = rl.cur;
    if ( cur != __rlim64_infinity && cur && cur < hi ) size = static_cast<usize>(cur);
  }
  if ( size > hi ) return;
  size = (size + (static_cast<usize>(pg) - 1)) & ~(static_cast<usize>(pg) - 1);
  const uintptr_t lo = hi - static_cast<uintptr_t>(size);

  __micron_main_stack.start = reinterpret_cast<addr_t *>(lo);
  __micron_main_stack.size = size;
#endif
}

};      // namespace micron
