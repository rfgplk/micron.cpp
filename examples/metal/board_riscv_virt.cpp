//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/port/backends/__mport_abi.hpp"

namespace
{
void
uart_put(char __c) noexcept
{
  auto *const __uart = reinterpret_cast<volatile unsigned char *>(0x10000000u);
  while ( !(__uart[5] & 0x20) ) { }
  __uart[0] = static_cast<unsigned char>(__c);
}
}

extern "C" {

void
mc_mport_write_diag(const char *__s, mc_mport_usize __n)
{
  for ( mc_mport_usize __i = 0; __i < __n; ++__i ) {
    if ( __s[__i] == '\n' ) uart_put('\r');
    uart_put(__s[__i]);
  }
}

void
mc_mport_halt(int __code)
{
  asm volatile("fence iorw, iorw" : : : "memory");
  *reinterpret_cast<volatile mc_mport_u32 *>(0x100000u) = __code == 1 ? 0x5555u : 0x13333u;
  for ( ;; ) asm volatile("wfi" : : : "memory");
}

mc_mport_i64
mc_mport_mono_ns(void)
{
  // NOTE: qemu virt exposes a ten megahertz machine timer
  return static_cast<mc_mport_i64>(*reinterpret_cast<volatile unsigned long *>(0x200bff8u) * 100UL);
}
}
