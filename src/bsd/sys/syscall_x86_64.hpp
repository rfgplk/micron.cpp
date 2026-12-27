//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__syscall_codes.hpp"

namespace micron
{
// carry marks errors; fork also reports the child in the second result register
inline __attribute__((always_inline)) long
__do_syscall(long n, long a = 0, long b = 0, long c = 0, long d = 0, long e = 0, long f = 0) noexcept
{
  const bool fork = n == SYS_fork;
  register long r10 asm("r10") = d;
  register long r8 asm("r8") = e;
  register long r9 asm("r9") = f;
  asm volatile("syscall; jnc 1f; neg %%rax; 1:"
               : "+a"(n), "+d"(c), "+r"(r10), "+r"(r8), "+r"(r9), "+D"(a), "+S"(b)
               :
               : "rcx", "r11", "cc", "memory");
  return fork && n >= 0 && c ? 0 : n;
}

// In the nine-word C call, args 7 and 8 already follow arg 6 on the stack.
// Reserve a separate stack frame so signal delivery cannot overwrite our return address.
[[gnu::naked, gnu::noinline]] inline long
__do_syscall(long, long, long, long, long, long, long, long, long = 0) noexcept
{
  asm volatile("mov %rdi,%rax; mov %rsi,%rdi; mov %rdx,%rsi; mov %rcx,%rdx;"
               "mov %r8,%r10; mov %r9,%r8; mov 8(%rsp),%r9;"
               "sub $24,%rsp; mov 40(%rsp),%rcx; mov %rcx,8(%rsp);"
               "mov 48(%rsp),%rcx; mov %rcx,16(%rsp); syscall; jnc 1f; neg %rax; 1: add $24,%rsp; ret");
}
}      // namespace micron
