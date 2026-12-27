//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__syscall_codes.hpp"

namespace micron
{
inline __attribute__((always_inline)) long
__do_syscall(long n, long a = 0, long b = 0, long c = 0, long d = 0, long e = 0, long f = 0, long g = 0, long h = 0) noexcept
{
  register long x0 asm("x0") = a;
  register long x1 asm("x1") = b;
  register long x2 asm("x2") = c;
  register long x3 asm("x3") = d;
  register long x4 asm("x4") = e;
  register long x5 asm("x5") = f;
  register long x6 asm("x6") = g;
  register long x7 asm("x7") = h;
  register long x17 asm("x17") = n;
  // carry marks errors; fork also reports the child in the second result register
  asm volatile("svc #0; cneg x0, x0, cs"
               : "+r"(x0), "+r"(x1)
               : "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x6), "r"(x7), "r"(x17)
               : "cc", "memory");
  return n == SYS_fork && x0 >= 0 && x1 ? 0 : x0;
}
}      // namespace micron
