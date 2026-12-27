//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__syscall_codes.hpp"

namespace micron
{
// regparm puts the number in eax and leaves the arguments after the return address
// preserve edx for wide results and sign extend errors
template<typename... Args>
[[gnu::naked, gnu::noinline, gnu::regparm(1)]] inline long long
__syscall_pair(long, Args...) noexcept
{
  asm volatile("int $0x80; jnc 1f; neg %eax; cltd; 1: ret");
}

template<typename... Args>
inline __attribute__((always_inline)) long
__do_syscall(long n, Args... args) noexcept
{
  const auto result = __syscall_pair(n, args...);
  if ( n == SYS_fork && result > 0 && (result >> 32) ) return 0;
  return static_cast<long>(result);
}
}
