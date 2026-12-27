//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#pragma once

// NOTE: __syscall_ulong_type comes from bits-types.hpp through types.hpp
#include "../../syscall.hpp"
#include "../../types.hpp"

namespace micron
{

namespace posix
{

inline int
getcpu(u32 *cpu, u32 *node)
{
  struct __lwpctl {
    volatile int current, counter;
  };
  __lwpctl *control = nullptr;
  const long r = micron::syscall(SYS__lwp_ctl, 1, &control);
  if ( r < 0 ) return static_cast<int>(r);
  const int current = control->current;
  if ( current < 0 ) return -1;
  if ( cpu ) *cpu = static_cast<u32>(current);
  if ( node ) *node = 0;
  return 0;
}

inline int
getcpu(void)
{
  u32 cpu;
  const int r = getcpu(&cpu, nullptr);
  return r < 0 ? r : static_cast<int>(cpu);
}

constexpr static const int cpu_setsize = sizeof(long) == 4 ? 32 : 256;
constexpr static const int __ncpubits = sizeof(__syscall_ulong_type) * 8;

constexpr usize
cpu_bits_size(usize count)
{
  return (count / __ncpubits + (count % __ncpubits != 0)) * sizeof(__syscall_ulong_type);
}

template<usize N> struct __cpu_set_t {
  static constexpr usize words = (N + __ncpubits - 1) / __ncpubits;
  unsigned long __bits[words]{};

  constexpr __cpu_set_t(void) { cpu_zero(); }

  constexpr __cpu_set_t(usize cpu) { cpu_set(cpu); }

  constexpr void
  cpu_set(usize cpu)
  {
    if ( cpu >= N ) return;      // bound: __bits[] is unchecked
    __bits[cpu / __ncpubits] |= 1UL << (cpu % __ncpubits);
  }

  constexpr void
  cpu_clr(usize cpu)
  {
    if ( cpu >= N ) return;
    __bits[cpu / __ncpubits] &= ~(1UL << (cpu % __ncpubits));
  }

  constexpr bool
  cpu_isset(usize cpu) const
  {
    if ( cpu >= N ) return false;
    return (__bits[cpu / __ncpubits] & (1UL << (cpu % __ncpubits))) != 0;
  }

  constexpr void
  cpu_zero()
  {
    for ( auto &b : __bits ) b = 0;
  }

  constexpr usize
  cpu_count() const
  {
    usize cnt = 0;
    for ( auto b : __bits ) {
      for ( int i = 0; i < __ncpubits; ++i )
        if ( b & (1UL << i) ) ++cnt;
    }
    return cnt;
  }

  constexpr void
  cpu_and(const __cpu_set_t &other)
  {
    for ( usize i = 0; i < words; ++i ) __bits[i] &= other.__bits[i];
  }

  constexpr void
  cpu_or(const __cpu_set_t &other)
  {
    for ( usize i = 0; i < words; ++i ) __bits[i] |= other.__bits[i];
  }

  constexpr void
  cpu_xor(const __cpu_set_t &other)
  {
    for ( usize i = 0; i < words; ++i ) __bits[i] ^= other.__bits[i];
  }

  constexpr bool
  cpu_equal(const __cpu_set_t &other) const
  {
    for ( usize i = 0; i < words; ++i )
      if ( __bits[i] != other.__bits[i] ) return false;
    return true;
  }

  constexpr usize
  size() const
  {
    return sizeof(__bits);
  }
};

template<usize N> struct __cpu_set_s_t {
  static constexpr usize words = N;
  unsigned long __bits[words]{};

  constexpr void
  cpu_set_s(usize cpu)
  {
    if ( cpu / __ncpubits >= words ) return;      // bound: __bits[] is unchecked
    __bits[cpu / __ncpubits] |= 1UL << (cpu % __ncpubits);
  }

  constexpr void
  cpu_clr_s(usize cpu)
  {
    if ( cpu / __ncpubits >= words ) return;
    __bits[cpu / __ncpubits] &= ~(1UL << (cpu % __ncpubits));
  }

  constexpr bool
  cpu_isset_s(usize cpu) const
  {
    if ( cpu / __ncpubits >= words ) return false;
    return (__bits[cpu / __ncpubits] & (1UL << (cpu % __ncpubits))) != 0;
  }

  constexpr void
  cpu_zero_s()
  {
    for ( auto &b : __bits ) b = 0;
  }

  constexpr usize
  cpu_count_s() const
  {
    usize cnt = 0;
    for ( auto b : __bits ) {
      for ( int i = 0; i < __ncpubits; ++i )
        if ( b & (1UL << i) ) ++cnt;
    }
    return cnt;
  }

  constexpr void
  cpu_and_s(const __cpu_set_s_t &other)
  {
    for ( usize i = 0; i < words; ++i ) __bits[i] &= other.__bits[i];
  }

  constexpr void
  cpu_or_s(const __cpu_set_s_t &other)
  {
    for ( usize i = 0; i < words; ++i ) __bits[i] |= other.__bits[i];
  }

  constexpr void
  cpu_xor_s(const __cpu_set_s_t &other)
  {
    for ( usize i = 0; i < words; ++i ) __bits[i] ^= other.__bits[i];
  }

  constexpr bool
  cpu_equal_s(const __cpu_set_s_t &other) const
  {
    for ( usize i = 0; i < words; ++i )
      if ( __bits[i] != other.__bits[i] ) return false;
    return true;
  }
};

template<usize N = cpu_setsize>
constexpr auto
cpu_alloc()
{
  return __cpu_set_s_t<(N + __ncpubits - 1) / __ncpubits>{};
}

constexpr void
cpu_free(auto &)
{
}      // no-op in constexpr context

using cpu_set_t = __cpu_set_t<cpu_setsize>;

}      // namespace posix
};      // namespace micron
