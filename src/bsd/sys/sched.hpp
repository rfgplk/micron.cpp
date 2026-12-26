//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../errno.hpp"
#include "../../bsd/sys/types.hpp"
#include "../../types.hpp"
#include "cpu.hpp"

#ifndef _BITS_TYPES_STRUCT_SCHED_PARAM
#define _BITS_TYPES_STRUCT_SCHED_PARAM 1

struct sched_param {
  int sched_priority;
};

#endif

namespace micron
{

namespace posix
{

struct sched_param {
  int sched_priority;
};

inline int
sched_yield()
{
  return static_cast<int>(micron::syscall(SYS_sched_yield));
}

inline int
sched_getparam(pid_t pid, sched_param &params)
{
  return static_cast<int>(micron::syscall(SYS_sched_getparam, pid, &params));
}

inline int
sched_setparam(pid_t pid, const sched_param &params)
{
  return static_cast<int>(micron::syscall(SYS_sched_setparam, pid, &params));
}

inline int
sched_setscheduler(pid_t pid, int policy, sched_param &params)
{
  return static_cast<int>(micron::syscall(SYS_sched_setscheduler, pid, policy, &params));
}

inline int
sched_getscheduler(pid_t pid)
{
  return static_cast<int>(micron::syscall(SYS_sched_getscheduler, pid));
}

inline int
sched_setaffinity(pid_t pid, usize cpusetsize, const cpu_set_t &mask)
{
  if ( cpusetsize > sizeof(mask) ) return -error::invalid_arg;
  return static_cast<int>(micron::syscall(SYS_cpuset_setaffinity, 3, pid ? 9 : 1, pid ? pid : -1, cpusetsize, &mask));
}

inline int
sched_getaffinity(pid_t pid, usize cpusetsize, cpu_set_t &mask)
{
  if ( cpusetsize > sizeof(mask) ) return -error::invalid_arg;
  const int r = static_cast<int>(micron::syscall(SYS_cpuset_getaffinity, 3, pid ? 9 : 1, pid ? pid : -1, cpusetsize, &mask));
  if ( !r && cpusetsize < sizeof(mask) )
    __builtin_memset(reinterpret_cast<byte *>(&mask) + cpusetsize, 0, sizeof(mask) - cpusetsize);
  return r;
}

constexpr static const int sched_other = 2;
constexpr static const int sched_fifo = 1;
constexpr static const int sched_rr = 3;
constexpr static const int sched_normal = 2;
};      // namespace posix
};      // namespace micron
