//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../../memory/cmemory.hpp"
#include "../../syscall.hpp"
#include "system.hpp"

#include "../__includes.hpp"

namespace micron
{

namespace posix
{
constexpr usize nr_open = 1024;

constexpr usize ngroups_max = 1023;    /* supplemental group ids are available */
constexpr usize arg_max = 524288;       /* # bytes of args + environ for exec() */
constexpr usize link_max = 127;         /* # links a file may have */
constexpr usize max_canon = 255;        /* size of the canonical input queue */
constexpr usize max_input = 255;        /* size of the type-ahead buffer */
constexpr usize name_max = 255;         /* # chars in a file name */
constexpr usize path_max = 1024;        /* # chars in a path name including nul */
constexpr usize pipe_buf = 512;        /* # bytes in atomic write to a pipe */
constexpr usize xattr_name_max = 255;   /* # chars in an extended attribute name */
constexpr usize xattr_size_max = 65536; /* size of an extended attribute value (64k) */
constexpr usize xattr_list_max = 65536; /* size of extended attribute namelist (64k) */

constexpr usize rtsig_max = 62;

constexpr static const int prio_min = -20;
constexpr static const int prio_max = 20;

constexpr static const int prio_process = 0;
constexpr static const int prio_pgrp = 1;
constexpr static const int prio_user = 2;

// in order of defines
enum class limits : rlim_t {
  cpu_time = 0,
  file_size = 1,
  data_segment = 2,
  stack_size = 3,
  core = 4,
  resident_set = 5,
  processes = 7,
  files = 8,
  memlocks = 6,
  virtual_memory = 10,
  socket_buffer = 9,
  terminals = 11,
  swap = 12,
  kqueues = 13,
  umtx = 14,
  pipe_buffer = 15,
  none
};

constexpr static const rlim_t rlimit_cpu = 0;
constexpr static const rlim_t rlimit_fsize = 1;
constexpr static const rlim_t rlimit_data = 2;
constexpr static const rlim_t rlimit_stack = 3;
constexpr static const rlim_t rlimit_core = 4;
constexpr static const rlim_t rlimit_rss = 5;
constexpr static const rlim_t rlimit_nproc = 7;
constexpr static const rlim_t rlimit_nofile = 8;
constexpr static const rlim_t rlimit_ofile = 8;
constexpr static const rlim_t rlimit_memlock = 6;
constexpr static const rlim_t rlimit_as = 10;
inline constexpr rlim_t rlimit_sbsize = 9;
inline constexpr rlim_t rlimit_npts = 11;
inline constexpr rlim_t rlimit_swap = 12;
inline constexpr rlim_t rlimit_kqueues = 13;
inline constexpr rlim_t rlimit_umtxp = 14;
inline constexpr rlim_t rlimit_pipebuf = 15;
constexpr static const rlim_t rlimit_nlimits = 16;

constexpr static const rlim_t rlim_infinity = 0x7fffffffffffffffULL;
constexpr static const u64 rlim64_infinity = 0x7fffffffffffffffULL;
constexpr static const unsigned long long rlim_saved_max = ~static_cast<unsigned long long>(0);
constexpr static const unsigned long long rlim_saved_cur = ~static_cast<unsigned long long>(0);

struct rlimit_t {
  rlim_t rlim_cur;
  rlim_t rlim_max;
};

// prlimit64 ALWAYS uses 64-bit fields regardless of arch
struct rlimit64_t {
  u64 rlim_cur;
  u64 rlim_max;
};

// Micron's rlim_t is 64-bit even where the legacy syscalls take two 32-bit longs.
static_assert(sizeof(rlimit_t) == sizeof(rlimit64_t));

inline auto
getrlimit(limits lm, rlimit_t &rl)
{
  return micron::syscall(SYS_getrlimit, static_cast<i32>(lm), &rl);
}

inline auto
setrlimit(limits lm, rlimit_t &rl)
{
  return micron::syscall(SYS_setrlimit, static_cast<i32>(lm), &rl);
}

inline auto
get_limits(limits lm, rlimit_t &rl)
{
  return getrlimit(lm, rl);
}

inline auto
set_limits(limits lm, rlimit_t &rl)
{
  return setrlimit(lm, rl);
}

inline long
__limits(pid_t pid, int resource, const rlimit64_t *in, rlimit64_t *out)
{
  if ( pid && pid != getpid() ) {
    const int mib[] = { 1, 14, 37, pid, resource };
    usize size = sizeof(rlimit64_t);
    return sysctl(mib, 5, out, out ? &size : nullptr, in, in ? size : 0);
  }
  if ( out ) {
    const long r = micron::syscall(SYS_getrlimit, resource, out);
    if ( r < 0 ) return r;
  }
  return in ? micron::syscall(SYS_setrlimit, resource, in) : 0;
}

inline auto
get_process_limits(pid_t pid, rlim_t lm, rlimit64_t &out)
{
  return __limits(pid, static_cast<i32>(lm), nullptr, &out);
}

inline auto
set_process_limits(pid_t pid, rlim_t lm, rlimit64_t &in)
{
  return __limits(pid, static_cast<i32>(lm), &in, nullptr);
}

// with the out
inline auto
set_process_limits(pid_t pid, rlim_t lm, rlimit64_t &in, rlimit64_t &out)
{
  return __limits(pid, static_cast<i32>(lm), &in, &out);
}

inline auto
prlimit_out(pid_t pid, rlim_t lm, rlimit64_t &out)
{
  return __limits(pid, static_cast<i32>(lm), nullptr, &out);
}

inline auto
prlimit_in(pid_t pid, rlim_t lm, rlimit64_t &in)
{
  return __limits(pid, static_cast<i32>(lm), &in, nullptr);
}

// with the out
inline auto
prlimit(pid_t pid, rlim_t lm, rlimit64_t &in, rlimit64_t &out)
{
  return __limits(pid, static_cast<i32>(lm), &in, &out);
}

// helper class
struct limits_t {
  rlimit64_t lim[rlimit_nlimits] = {};      // zero-init: a failed get_process_limits leaves the entry 0, not garbage
  ~limits_t() = default;

  limits_t(const pid_t proc = 0)      // for us by default
  {
    for ( rlim_t i = 0; i < rlimit_nlimits; i++ ) get_process_limits(proc, i, lim[i]);
  }

  limits_t(const limits_t &o) { micron::voidcpy(lim, o.lim, sizeof(rlimit64_t) * rlimit_nlimits); }

  limits_t(limits_t &&o)
  {
    micron::voidcpy(lim, o.lim, sizeof(rlimit64_t) * rlimit_nlimits);
    micron::memset(o.lim, 0x0, sizeof(rlimit64_t) * rlimit_nlimits);
  }

  limits_t &
  operator=(const limits_t &o)
  {
    if ( this == &o ) return *this;
    micron::voidcpy(lim, o.lim, sizeof(rlimit64_t) * rlimit_nlimits);
    return *this;
  }

  limits_t &
  operator=(limits_t &&o)
  {
    if ( this == &o ) return *this;
    micron::voidcpy(lim, o.lim, sizeof(rlimit64_t) * rlimit_nlimits);
    micron::memset(o.lim, 0x0, sizeof(rlimit64_t) * rlimit_nlimits);
    return *this;
  }
};

};      // namespace posix
};      // namespace micron

;
