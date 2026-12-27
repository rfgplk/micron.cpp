//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "bits/__arch.hpp"
#include "type_traits.hpp"

#if defined(__micron_arch_wasm32)
#error "micron: FreeBSD syscalls are unavailable in the native WebAssembly backend"
#elif !defined(__micron_os_freebsd)
#error "Use a FreeBSD compiler target for the native syscall ABI"
#elif defined(__micron_arch_x86)
#include "bsd/sys/syscall_i386.hpp"
#elif defined(__micron_arch_amd64)
#include "bsd/sys/syscall_x86_64.hpp"
#elif defined(__micron_arch_arm64)
#include "bsd/sys/syscall_arm64.hpp"
#else
#error "FreeBSD syscall support requires i386 or amd64 or AArch64"
#endif
#include "bits/__syscall_codes.hpp"

namespace micron
{

namespace __impl
{

template<typename T>
concept __syscall_arg = (micron::is_integral_v<T> || micron::is_pointer_v<T> || micron::is_enum_v<T> || micron::is_null_pointer_v<T>)
                        && sizeof(T) <= sizeof(long long);

template<__syscall_arg T>
inline __attribute__((always_inline)) auto
__coerce(T __v) noexcept
{
  if constexpr ( micron::is_null_pointer_v<T> )
    return 0L;
  else if constexpr ( micron::is_pointer_v<T> )
    return static_cast<long int>(reinterpret_cast<__tt_size_t>(__v));
  else if constexpr ( sizeof(T) > sizeof(long) )
    return static_cast<long long>(__v);
  else
    return static_cast<long int>(__v);
}

};      // namespace __impl

template<__impl::__syscall_arg... Args>
  requires(sizeof...(Args) <= 8)
inline __attribute__((always_inline)) long int
syscall(long int __n, Args... __args) noexcept
{
  return __do_syscall(__n, __impl::__coerce(__args)...);
}

// The assembly converts kernel errors to negative FreeBSD errno values.
inline constexpr long __syscall_errno_max = 97;

inline constexpr bool
syscall_failed(long int __r) noexcept
{
  return static_cast<unsigned long int>(__r) >= static_cast<unsigned long int>(-__syscall_errno_max);
}

inline __attribute__((always_inline)) int
syscall_errno(long int __r) noexcept
{
  return static_cast<int>(-__r);
}

inline constinit thread_local bool __initial_thread = false;

inline long
__thread_id() noexcept
{
  long tid;
  const long r = micron::syscall(SYS_thr_self, &tid);
  return r < 0 ? r : tid;
}
};      // namespace micron
