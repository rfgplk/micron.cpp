//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bsd/sys/types.hpp"
#include "../../syscall.hpp"
#include "../../types.hpp"
#include "../process/sched.hpp"
#include "../sysctl.hpp"
#include "cpu.hpp"
#include "sched.hpp"

namespace micron
{

namespace posix
{

inline posix::pid_t
setsid(void)
{
  return static_cast<posix::pid_t>(micron::syscall(SYS_setsid));
}

inline posix::pid_t
setpgid(posix::pid_t pid, posix::pid_t gpid)
{
  return static_cast<posix::pid_t>(micron::syscall(SYS_setpgid, pid, gpid));
}

// NOTE: on i386/arm32 the bare setuid/getuid/setgid/getgid/geteuid/getegid syscalls are the legacy 16-bit-UID forms
inline constexpr auto __sys_setuid = SYS_setuid;
inline constexpr auto __sys_setgid = SYS_setgid;
inline constexpr auto __sys_getuid = SYS_getuid;
inline constexpr auto __sys_getgid = SYS_getgid;
inline constexpr auto __sys_geteuid = SYS_geteuid;
inline constexpr auto __sys_getegid = SYS_getegid;

inline i32
setuid(posix::uid_t uid)
{
  return static_cast<i32>(micron::syscall(__sys_setuid, uid));
}

inline i32
setgid(posix::gid_t gid)
{
  return static_cast<i32>(micron::syscall(__sys_setgid, gid));
}

inline posix::pid_t
getsid(void)
{
  return static_cast<posix::pid_t>(micron::syscall(SYS_getsid, 0));
}

inline pid_t
gettid(void)
{
  return static_cast<pid_t>(micron::__thread_id());
}

inline pid_t
getpid(void)
{
  return static_cast<pid_t>(micron::syscall(SYS_getpid));
}

inline pid_t
getppid(void)
{
  return static_cast<pid_t>(micron::syscall(SYS_getppid));
}

inline gid_t
getgid(void)
{
  return static_cast<gid_t>(micron::syscall(__sys_getgid));
}

inline gid_t
getegid(void)
{
  return static_cast<gid_t>(micron::syscall(__sys_getegid));
}

inline uid_t
getuid(void)
{
  return static_cast<uid_t>(micron::syscall(__sys_getuid));
}

inline uid_t
geteuid(void)
{
  return static_cast<uid_t>(micron::syscall(__sys_geteuid));
}

inline auto
get_scheduler(pid_t pid) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_sched_getscheduler, pid));
}

inline auto
set_scheduler(pid_t pid, int sched, sched_param &prio) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_sched_setscheduler, pid, sched, &prio));
}

inline auto
get_affinity(pid_t pid, cpu_set_t &mask) -> i32
{
  return sched_getaffinity(pid, sizeof(mask), mask);
}

inline auto
set_attrs(pid_t pid, sched_attr &mask, int options) -> i32
{
  if ( mask.size > sizeof(mask) ) {
    mask.size = sizeof(mask);
    return -E2BIG;
  }
  if ( options || mask.sched_flag || mask.sched_runtime || mask.sched_deadline || mask.sched_period ) return -error::op_not_supported;
  sched_param p{ static_cast<int>(mask.sched_priority) };
  return sched_setscheduler(pid, mask.sched_policy, p);
}

inline auto
get_attrs(pid_t pid, sched_attr &mask, int options) -> i32
{
  if ( options ) return -error::invalid_arg;
  sched_param p{};
  const int policy = sched_getscheduler(pid);
  if ( policy < 0 ) return policy;
  const int r = sched_getparam(pid, p);
  if ( r < 0 ) return r;
  mask = {};
  mask.size = sizeof(mask);
  mask.sched_policy = policy;
  mask.sched_priority = p.sched_priority;
  return 0;
}

inline auto
set_affinity(pid_t pid, cpu_set_t &mask) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_cpuset_setaffinity, 3, pid ? 9 : 1, pid ? pid : -1, sizeof(mask), &mask));
}

inline auto
get_priority(int which, pid_t pid) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_getpriority, which, pid));
}

inline auto
set_priority(int which, pid_t pid, int prio) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_setpriority, which, pid, prio));
}

inline auto
raise(i32 sig) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_thr_kill2, getpid(), gettid(), sig));
}

inline auto
tgkill(posix::pid_t pid, long unsigned int tid, int sig) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_thr_kill2, pid, tid, sig));
}

inline auto
kill(posix::pid_t pid, int sig) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_kill, pid, sig));
}

inline auto
pause(void) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_poll, nullptr, 0, -1));
}

inline auto
exit(int r) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_exit, r));
}

struct utsname_t {
  char sysname[65];
  char nodename[65];
  char release[65];
  char version[65];
  char machine[65];
  char domainname[65];
};

inline auto
uname(utsname_t &buf) -> i32
{
  buf = {};
  auto read = [](const char *key, char (&field)[65]) -> long {
    char value[1024]{};
    usize n = sizeof(value);
    const long r = sysctlbyname(key, value, &n);
    if ( r < 0 ) return r;
    for ( usize i = 0; i < 64 && value[i]; ++i ) field[i] = value[i];
    return 0;
  };
  long r;
  if ( (r = read("kern.ostype", buf.sysname)) < 0 || (r = read("kern.hostname", buf.nodename)) < 0
       || (r = read("kern.osrelease", buf.release)) < 0 || (r = read("kern.version", buf.version)) < 0
       || (r = read("hw.machine", buf.machine)) < 0 ) return static_cast<i32>(r);
  return 0;
}

constexpr unsigned int grnd_nonblock = 0x0001;
constexpr unsigned int grnd_random = 0x0002;
constexpr unsigned int grnd_insecure = 0x0004;

inline auto
getrandom(void *buf, usize len, unsigned int flags) -> max_t
{
  return micron::syscall(SYS_getrandom, buf, len, flags);
}

inline auto
membarrier(int cmd, unsigned int flags, int cpu_id) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_membarrier, cmd, flags, cpu_id));
}

inline auto
reboot(unsigned int cmd) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_reboot, cmd));
}

// >=5.3
inline auto
pidfd_open(posix::pid_t pid, unsigned int flags) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_pdopenpid, pid, flags | 3 /* PD_DAEMON | PD_CLOEXEC */));
}

// >=5.1
inline auto
pidfd_send_signal(int pidfd, int sig, void *info, unsigned int flags) -> i32
{
  if ( flags || info ) return -error::op_not_supported;
  return static_cast<i32>(micron::syscall(SYS_pdkill, pidfd, sig));
}
};      // namespace posix

inline uid_t
this_pid()
{
  return static_cast<uid_t>(posix::getpid());
}

};      // namespace micron
