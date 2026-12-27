//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../syscall.hpp"
#include "../../types.hpp"

#include "auxv.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// getauxval

namespace micron
{

inline constexpr usize __auxv_cache_max = 48;

struct __auxv_cache_t {
  auxv_t e[__auxv_cache_max];
  usize n;
  u32 state;      // 0 = unread, 1 = published, 2 = reading
};

inline __auxv_cache_t __auxv_cache{};

[[gnu::cold, gnu::noinline]] inline void
__auxv_load(void) noexcept
{
  u32 expected = 0;
  if ( !__atomic_compare_exchange_n(&__auxv_cache.state, &expected, 2u, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) ) {
    while ( __atomic_load_n(&__auxv_cache.state, __ATOMIC_ACQUIRE) != 1u ) { }
    return;
  }
  if ( __ehdr_usable() ) {
    const auto *eh = reinterpret_cast<const ehdr_t *>(__ehdr_start);
    auto *e = __auxv_cache.e;
    e[0] = { at_phdr, reinterpret_cast<uintptr_t>(eh) + eh->e_phoff };
    e[1] = { at_phent, eh->e_phentsize };
    e[2] = { at_phnum, eh->e_phnum };
    e[3] = { at_pagesz, 4096 };
    __auxv_cache.n = 4;
  }
  static char path[1024];
  usize size = sizeof(path);
  const int mib[]{ 1, 48, static_cast<int>(micron::syscall(SYS_getpid)), 5 };
  if ( !micron::syscall(SYS___sysctl, mib, 4, path, &size, nullptr, 0) && size && path[0] )
    __auxv_cache.e[__auxv_cache.n++] = { at_execpath, reinterpret_cast<uintptr_t>(path) };
  __atomic_store_n(&__auxv_cache.state, 1u, __ATOMIC_RELEASE);
}

inline unsigned long
getauxval(unsigned long type) noexcept
{
  if ( __atomic_load_n(&__auxv_cache.state, __ATOMIC_ACQUIRE) != 1u ) [[unlikely]]
    __auxv_load();
  for ( usize i = 0; i < __auxv_cache.n; ++i ) {
    if ( static_cast<unsigned long>(__auxv_cache.e[i].a_type) == type ) return __auxv_cache.e[i].a_val;
  }
  return 0;
}

inline bool
auxval_has(unsigned long type) noexcept
{
  if ( __atomic_load_n(&__auxv_cache.state, __ATOMIC_ACQUIRE) != 1u ) [[unlikely]]
    __auxv_load();
  for ( usize i = 0; i < __auxv_cache.n; ++i ) {
    if ( static_cast<unsigned long>(__auxv_cache.e[i].a_type) == type ) return true;
  }
  return false;
}

template<typename T = void>
inline T *
getauxptr(unsigned long type) noexcept
{
  return reinterpret_cast<T *>(getauxval(type));
}

};      // namespace micron
