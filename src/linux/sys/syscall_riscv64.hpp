//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../type_traits.hpp"

namespace micron
{

namespace __impl
{

template<typename T>
concept __syscall_arg = (micron::is_integral_v<T> || micron::is_pointer_v<T> || micron::is_enum_v<T> || micron::is_null_pointer_v<T>)
                        && sizeof(T) <= sizeof(long int);

template<__syscall_arg T>
inline __attribute__((always_inline)) long int
__coerce(T __v) noexcept
{
  if constexpr ( micron::is_null_pointer_v<T> )
    return 0L;
  else if constexpr ( micron::is_pointer_v<T> )
    return static_cast<long int>(reinterpret_cast<__tt_size_t>(__v));
  else
    return static_cast<long int>(__v);
}

};      // namespace __impl

inline __attribute__((always_inline)) long int
__do_syscall(long int __n) noexcept
{
  register long int __a7reg asm("a7") = __n;
  register long int __a0reg asm("a0");
  asm volatile("ecall" : "=r"(__a0reg) : "r"(__a7reg) : "memory");
  return __a0reg;
}

inline __attribute__((always_inline)) long int
__do_syscall(long int __n, long int __a1) noexcept
{
  register long int __a7reg asm("a7") = __n;
  register long int __a0reg asm("a0") = __a1;
  asm volatile("ecall" : "+r"(__a0reg) : "r"(__a7reg) : "memory");
  return __a0reg;
}

inline __attribute__((always_inline)) long int
__do_syscall(long int __n, long int __a1, long int __a2) noexcept
{
  register long int __a7reg asm("a7") = __n;
  register long int __a0reg asm("a0") = __a1;
  register long int __a1reg asm("a1") = __a2;
  asm volatile("ecall" : "+r"(__a0reg) : "r"(__a7reg), "r"(__a1reg) : "memory");
  return __a0reg;
}

inline __attribute__((always_inline)) long int
__do_syscall(long int __n, long int __a1, long int __a2, long int __a3) noexcept
{
  register long int __a7reg asm("a7") = __n;
  register long int __a0reg asm("a0") = __a1;
  register long int __a1reg asm("a1") = __a2;
  register long int __a2reg asm("a2") = __a3;
  asm volatile("ecall" : "+r"(__a0reg) : "r"(__a7reg), "r"(__a1reg), "r"(__a2reg) : "memory");
  return __a0reg;
}

inline __attribute__((always_inline)) long int
__do_syscall(long int __n, long int __a1, long int __a2, long int __a3, long int __a4) noexcept
{
  register long int __a7reg asm("a7") = __n;
  register long int __a0reg asm("a0") = __a1;
  register long int __a1reg asm("a1") = __a2;
  register long int __a2reg asm("a2") = __a3;
  register long int __a3reg asm("a3") = __a4;
  asm volatile("ecall" : "+r"(__a0reg) : "r"(__a7reg), "r"(__a1reg), "r"(__a2reg), "r"(__a3reg) : "memory");
  return __a0reg;
}

inline __attribute__((always_inline)) long int
__do_syscall(long int __n, long int __a1, long int __a2, long int __a3, long int __a4, long int __a5) noexcept
{
  register long int __a7reg asm("a7") = __n;
  register long int __a0reg asm("a0") = __a1;
  register long int __a1reg asm("a1") = __a2;
  register long int __a2reg asm("a2") = __a3;
  register long int __a3reg asm("a3") = __a4;
  register long int __a4reg asm("a4") = __a5;
  asm volatile("ecall" : "+r"(__a0reg) : "r"(__a7reg), "r"(__a1reg), "r"(__a2reg), "r"(__a3reg), "r"(__a4reg) : "memory");
  return __a0reg;
}

inline __attribute__((always_inline)) long int
__do_syscall(long int __n, long int __a1, long int __a2, long int __a3, long int __a4, long int __a5, long int __a6) noexcept
{
  register long int __a7reg asm("a7") = __n;
  register long int __a0reg asm("a0") = __a1;
  register long int __a1reg asm("a1") = __a2;
  register long int __a2reg asm("a2") = __a3;
  register long int __a3reg asm("a3") = __a4;
  register long int __a4reg asm("a4") = __a5;
  register long int __a5reg asm("a5") = __a6;
  asm volatile("ecall" : "+r"(__a0reg) : "r"(__a7reg), "r"(__a1reg), "r"(__a2reg), "r"(__a3reg), "r"(__a4reg), "r"(__a5reg) : "memory");
  return __a0reg;
}

template<__impl::__syscall_arg... Args>
  requires(sizeof...(Args) <= 6)
inline __attribute__((always_inline)) long int
syscall(long int __n, Args... __args) noexcept
{
  return __do_syscall(__n, __impl::__coerce(__args)...);
}

inline __attribute__((always_inline)) bool
syscall_failed(long int __r) noexcept
{
  return static_cast<unsigned long int>(__r) >= static_cast<unsigned long int>(-4095L);
}

inline __attribute__((always_inline)) int
syscall_errno(long int __r) noexcept
{
  return static_cast<int>(-__r);
}

};      // namespace micron
