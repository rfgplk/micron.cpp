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
#include "../sysctl.hpp"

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
  return static_cast<int>(micron::syscall(SYS__sched_getparam, pid, 0, nullptr, &params));
}

inline int
sched_setparam(pid_t pid, const sched_param &params)
{
  return static_cast<int>(micron::syscall(SYS__sched_setparam, pid, 0, -1, &params));
}

inline int
sched_setscheduler(pid_t pid, int policy, sched_param &params)
{
  return static_cast<int>(micron::syscall(SYS__sched_setparam, pid, 0, policy, &params));
}

inline int
sched_getscheduler(pid_t pid)
{
  int policy;
  sched_param param{};
  const long r = micron::syscall(SYS__sched_getparam, pid, 0, &policy, &param);
  return r < 0 ? static_cast<int>(r) : policy;
}

inline int
sched_setaffinity(pid_t pid, usize cpusetsize, const cpu_set_t &mask)
{
  if ( cpusetsize > sizeof(mask) ) return -error::invalid_arg;
  return static_cast<int>(micron::syscall(SYS__sched_setaffinity, pid, pid ? 0 : micron::__thread_id(), cpusetsize, &mask));
}

inline int
sched_getaffinity(pid_t pid, usize cpusetsize, cpu_set_t &mask)
{
  if ( cpusetsize > sizeof(mask) ) return -error::invalid_arg;
  const int r = static_cast<int>(micron::syscall(SYS__sched_getaffinity, pid, pid ? 0 : micron::__thread_id(), cpusetsize, &mask));
  if ( !r && cpusetsize < sizeof(mask) )
    __builtin_memset(reinterpret_cast<byte *>(&mask) + cpusetsize, 0, sizeof(mask) - cpusetsize);
  // an empty affinity mask means the thread can run on any processor
  if ( !r && !mask.cpu_count() ) {
    const unsigned count = sysctl_value<unsigned>("hw.ncpu");
    for ( usize i = 0; i < count && i < cpusetsize * 8; ++i ) mask.cpu_set(i);
  }
  return r;
}

constexpr static const int sched_other = 0;
constexpr static const int sched_fifo = 1;
constexpr static const int sched_rr = 2;
constexpr static const int sched_normal = 0;
};      // namespace posix
};      // namespace micron
