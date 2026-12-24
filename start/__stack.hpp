//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include <micron/bits/__arch.hpp>

#include <micron/memory/stack.hpp>

#include <micron/port/backends/__syscall.hpp>

#include <micron/types.hpp>

#include "__auxv.hpp"

namespace micron
{

// Estimate the main stack's growth range. RLIMIT_STACK is a limit, not a mapped length.
inline void
__stack_init([[maybe_unused]] const auxv_t *auxv) noexcept
{
#if defined(__micron_freestanding)
  // NOTE: RLIMIT_STACK is resource #3 on every Linux ABI
  // prlimit64 always uses 64-bit rlimit fields regardless of the arch word size
  constexpr int __rlimit_stack = 3;
  constexpr u64 __rlim64_infinity = ~static_cast<u64>(0);

  if ( !auxv ) return;
  uintptr_t pg = __auxv_lookup(auxv, at_pagesz);
  if ( !pg || (pg & (pg - 1)) ) pg = 4096;

  // AT_EXECFN can straddle two pages. Include the page holding its terminator,
  // including when the final byte is exactly on a page boundary.
  const char *name = __auxv_lookup_ptr<const char>(auxv, at_execfn);
  if ( name )
    while ( *name ) ++name;
  uintptr_t top = reinterpret_cast<uintptr_t>(name);
  if ( !top ) top = __auxv_lookup(auxv, at_random);
  if ( top == 0 ) top = reinterpret_cast<uintptr_t>(auxv);
  const uintptr_t hi = (top & ~(pg - 1)) + pg;
  if ( !hi ) return;

  struct __rl64 {
    u64 cur;
    u64 max;
  } rl{ 0, 0 };

  usize size = static_cast<usize>(default_stack_size);
  const long pr = micron::syscall(SYS_prlimit64, static_cast<pid_t>(0), __rlimit_stack, nullptr, &rl);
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
