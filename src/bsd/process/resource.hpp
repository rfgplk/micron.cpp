//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../io/fsys.hpp"
#include "../../memory/cmemory.hpp"
#include "../../string/strings.hpp"
#include "../../syscall.hpp"
#include "../../types.hpp"

#include "../sys/limits.hpp"
#include "../sys/resource.hpp"
#include "../sys/sched.hpp"
#include "../sys/sysinfo.hpp"

namespace micron
{
// export it to ::micron
using rlim_t = posix::rlim_t;

struct proc_stat_t {
  pid_t pid;
  char comm[256];      // executable name (without path)
  char state;          // R=running, S=sleeping, D=disk-wait, Z=zombie, T=traced
  pid_t ppid;
  pid_t pgrp;
  int session;
  int tty_nr;
  pid_t tpgid;
  u32 flags;
  u64 minflt, cminflt;      // minor faults (self, waited children)
  u64 majflt, cmajflt;      // major faults (self, waited children)
  u64 utime, stime;         // user/system time in clock ticks
  i64 cutime, cstime;       // waited-children user/system ticks
  i64 priority, nice;
  i64 num_threads;
  u64 starttime;      // clock ticks since boot
  u64 vsize;          // virtual memory size in bytes
  i64 rss;            // resident set size in pages
  u64 rsslim;         // current soft limit on rss
};

// Process status from kern.proc.pid
struct proc_status_t {
  char name[256];
  char state;
  pid_t pid, ppid, tracerpid;
  uid_t uid[4];      // [0]=real [1]=eff [2]=saved [3]=fs
  gid_t gid[4];
  i32 fd_size;               // number of file descriptor slots
  u64 vm_peak, vm_size;      // kB
  u64 vm_lck, vm_pin;
  u64 vm_hwm, vm_rss;
  u64 vm_data, vm_stk;
  u64 vm_exe, vm_lib;
  u64 vm_pte, vm_swap;
  i64 threads;
  u64 sig_pnd, shd_pnd;      // pending signals (thread/process)
  u64 sig_blk, sig_ign, sig_cgt;
  u64 cap_inh, cap_prm, cap_eff, cap_bnd, cap_amb;      // hex bitmasks
  u64 voluntary_ctxt, nonvoluntary_ctxt;
};

// Combined snapshot of all observable process resources
struct proc_resource_t {
  proc_stat_t stat;
  proc_status_t status;
  posix::rusage_t usage;
  posix::limits_t limits;
};

struct process_capacity_t {
  u64 total_bytes{};
  u64 available_bytes{};
  u32 cpus{};
};

inline process_capacity_t
read_process_capacity()
{
  posix::cpu_set_t cpus{};
  return { posix::sysctl_value<u64>("hw.physmem64"), sysinfo{}.freeram,
           posix::sched_getaffinity(0, sizeof(cpus), cpus) == 0 ? static_cast<u32>(cpus.cpu_count()) : 1u };
}

template<typename Fn>
inline void
for_each_child(pid_t pid, Fn &&visit)
{
  if ( pid <= 0 ) pid = posix::getpid();
  const int mib[] = { 1, 47, 0, 0, sizeof(posix::kinfo_proc), 0x7fffffff };
  posix::__sysctl_records(mib, 6, [&](const posix::kinfo_proc &p) {
    if ( p.ppid == pid ) visit(p.pid);
  });
}

namespace __impl
{
inline posix::kinfo_proc
__process(pid_t pid)
{
  const int mib[] = { 1, 47, 1, pid > 0 ? pid : posix::getpid(), sizeof(posix::kinfo_proc), 1 };
  posix::kinfo_proc p{};
  usize size = sizeof(p);
  if ( posix::sysctl(mib, 6, &p, &size) < 0 || size != sizeof(p) ) return {};
  return p;
}

inline char
__process_state(unsigned state)
{
  return state < 8 ? "?IRSTZWL"[state] : '?';
}
}      // namespace __impl

constexpr long user_hz = 100;

inline proc_stat_t
read_proc_stat(pid_t pid = 0)
{
  const auto p = __impl::__process(pid);
  proc_stat_t s{};
  s.pid = p.pid;
  s.ppid = p.ppid;
  s.pgrp = p.pgid;
  s.session = p.sid;
  s.state = __impl::__process_state(p.state);
  __builtin_memcpy(s.comm, p.comm, sizeof(p.comm));
  s.nice = static_cast<int>(p.nice) - 20;
  s.num_threads = p.threads;
  s.vsize = p.vm_pages * getpagesizelive();
  s.rss = p.rss;
  s.rsslim = 0;
  s.minflt = p.counters[4];
  s.majflt = p.counters[5];
  auto ticks = [](timeval_t t) { return t.tv_sec * user_hz + t.tv_usec * user_hz / 1000000; };
  s.utime = ticks({ p.user_sec, static_cast<int>(p.user_usec) });
  s.stime = ticks({ p.sys_sec, static_cast<int>(p.sys_usec) });
  const auto boot = posix::sysctl_value<timeval_t>("kern.boottime");
  if ( p.pid && boot.tv_sec ) s.starttime = ticks({ p.start_sec, static_cast<int>(p.start_usec) }) - ticks(boot);
  return s;
}

inline proc_status_t
read_proc_status(pid_t pid = 0)
{
  const auto p = __impl::__process(pid);
  proc_status_t s{};
  s.pid = p.pid;
  s.ppid = p.ppid;
  s.state = __impl::__process_state(p.state);
  __builtin_memcpy(s.name, p.comm, sizeof(p.comm));
  s.uid[0] = p.ruid;
  s.uid[1] = s.uid[3] = p.uid;
  s.uid[2] = p.svuid;
  s.gid[0] = p.rgid;
  s.gid[1] = s.gid[3] = p.gid;
  s.gid[2] = p.svgid;
  const auto kb = getpagesizelive() / 1024;
  s.threads = p.threads;
  s.vm_size = p.vm_pages * getpagesizelive() / 1024;
  s.vm_rss = p.rss * kb;
  s.vm_data = p.data * kb;
  s.vm_stk = p.stack * kb;
  s.vm_exe = p.text * kb;
  s.vm_hwm = p.counters[0];
  s.voluntary_ctxt = p.counters[12];
  s.nonvoluntary_ctxt = p.counters[13];
  return s;
}

template<posix::limits L>
inline posix::rlimit64_t
get_limit(pid_t pid = 0)
{
  posix::rlimit64_t rl{};
  posix::get_process_limits(pid, static_cast<rlim_t>(L), rl);
  return rl;
}

template<posix::limits L>
inline int
set_limit(pid_t pid, posix::rlimit64_t rl)
{
  return static_cast<int>(posix::set_process_limits(pid, static_cast<rlim_t>(L), rl));
}

template<posix::limits L>
inline int
set_soft_limit(pid_t pid, rlim_t soft)
{
  posix::rlimit64_t rl{};
  if ( auto r = posix::get_process_limits(pid, static_cast<rlim_t>(L), rl); r < 0 ) return static_cast<int>(r);
  rl.rlim_cur = soft;
  return static_cast<int>(posix::set_process_limits(pid, static_cast<rlim_t>(L), rl));
}

template<posix::limits L>
inline int
set_hard_limit(pid_t pid, rlim_t hard)
{
  posix::rlimit64_t rl{};
  if ( auto r = posix::get_process_limits(pid, static_cast<rlim_t>(L), rl); r < 0 ) return static_cast<int>(r);
  rl.rlim_max = hard;
  return static_cast<int>(posix::set_process_limits(pid, static_cast<rlim_t>(L), rl));
}

inline int
apply_limits(pid_t pid, const posix::limits_t &lims)
{
  int err = 0;
  for ( rlim_t i = 0; i < posix::rlimit_nlimits; ++i ) {
    auto rl = lims.lim[i];
    auto r = posix::set_process_limits(pid, i, rl);
    if ( r < 0 && err == 0 ) err = static_cast<int>(r);
  }
  return err;
}


namespace __impl
{
inline posix::rusage_t
__proc_usage(const proc_stat_t &st, const proc_status_t &)
{
  const auto p = __process(st.pid);
  posix::rusage_t usage{};
  usage.ru_utime = { p.user_sec, static_cast<int>(p.user_usec) };
  usage.ru_stime = { p.sys_sec, static_cast<int>(p.sys_usec) };
  __builtin_memcpy(&usage.ru_maxrss, p.counters, sizeof(p.counters));
  return usage;
}

};      // namespace __impl

inline posix::rusage_t
get_rusage_proc(pid_t pid)
{
  return __impl::__proc_usage(read_proc_stat(pid), read_proc_status(pid));
}

inline proc_resource_t
get_process_resources(pid_t pid)
{
  if ( pid < 0 ) pid = 0;
  proc_resource_t res{ {}, {}, {}, posix::limits_t(pid) };
  res.stat = read_proc_stat(pid);
  res.status = read_proc_status(pid);
  if ( pid == 0 || pid == posix::getpid() )
    posix::getrusage(posix::rusage_self, res.usage);
  else
    res.usage = __impl::__proc_usage(res.stat, res.status);
  return res;
}

inline proc_resource_t
this_process_resources()
{
  return get_process_resources(0);
}

};      // namespace micron
