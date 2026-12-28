//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../../errno.hpp"
#include "../../syscall.hpp"
#include "../../types.hpp"
#include "../sys/types.hpp"
#include "../sysctl.hpp"

namespace micron
{
/* Bits in the third argument to `waitpid'.  */
constexpr static const i32 nohang = 1;   /* Don't block waiting.  */
constexpr static const i32 untraced = 2; /* Report status of stopped children.  */
/* Bits in the fourth argument to `waitid'.  */
constexpr static const i32 stopped = 2;                                /* Report stopped child (same as WUNTRACED). */
constexpr static const i32 exited = 32;                                 /* Report dead child.  */
constexpr static const i32 continued = 16;                              /* Report continued child.  */
constexpr static const i32 nowait = 0x10000;                        /* Don't reap, just poll status.  */
constexpr static const clock_t clocks_per_sec = 100;
constexpr static const i32 clock_realtime = 0;
/* Monotonic system-wide clock.  */
inline constexpr i32 clock_uptime = 3;
constexpr static const i32 clock_monotonic = 3;
/* High-resolution timer from the CPU.  */
constexpr static const i32 clock_process_cputime_id = 0x40000000;
/* Thread-specific CPU-time clock.  */
constexpr static const i32 clock_thread_cputime_id = 0x20000000;
inline constexpr i32 clock_monotonic_precise = 3;
inline constexpr i32 clock_monotonic_raw = clock_monotonic_precise;
/* Identifier for system-wide realtime clock, updated only on ticks.  */
constexpr static const i32 clock_realtime_coarse = 0;
/* Monotonic system-wide clock, updated only on ticks.  */
constexpr static const i32 clock_monotonic_coarse = 3;
/* Monotonic system-wide clock that includes time spent in suspension.  */
constexpr static const i32 clock_boottime = 3;
/* Like clock_realtime but in International Atomic Time.  */
constexpr static const i32 clock_tai = 16;
constexpr static const i32 timer_abstime = 1;

/* Flags for timerfd_create.  */
constexpr static const i32 tfd_cloexec = 0x400000; /* Set close-on-exec flag.  */
constexpr static const i32 tfd_nonblock = 4;  /* Set non-blocking flag.   */

/* Flags for timerfd_settime.  */
constexpr static const i32 tfd_timer_abstime = (1 << 0);       /* Absolute expiry time.          */
constexpr static const i32 tfd_timer_cancel_on_set = (1 << 1); /* Cancel on clock discontinuity. */

/* Flags for timer_create signal notification.  */
constexpr static const i32 sigev_none = 0;      /* No async notification.          */
constexpr static const i32 sigev_signal = 1;    /* Notify via signal.              */
constexpr static const i32 sigev_thread = 2;    /* Deliver via thread function.    */
constexpr static const i32 sigev_thread_id = 4; /* Deliver to specific thread.     */

struct timeval_t {
  time64_t tv_sec;              /* Seconds.  */
  posix::suseconds64_t tv_usec; /* Microseconds.  */
};

struct timespec_t {
  time64_t tv_sec; /* Seconds.  */
  slong_t tv_nsec; /* Nanoseconds.  */
};

// guard against Y2038
constexpr long __sys_clock_gettime = SYS___clock_gettime50;
constexpr long __sys_clock_settime = SYS___clock_settime50;
constexpr long __sys_clock_getres = SYS___clock_getres50;
constexpr long __sys_clock_nanosleep = SYS_clock_nanosleep;
constexpr long __sys_timerfd_settime = SYS_timerfd_settime;
constexpr long __sys_timerfd_gettime = SYS_timerfd_gettime;
constexpr long __sys_timer_settime = SYS___timer_settime50;
constexpr long __sys_timer_gettime = SYS___timer_gettime50;

struct itimerspec_t {
  timespec_t it_interval; /* Timer period (0 = one-shot).  */
  timespec_t it_value;    /* Initial expiry (0 = disarmed). */
};

struct itimerval_t {
  timeval_t it_interval; /* Timer period.  */
  timeval_t it_value;    /* Time until next expiry.  */
};

constexpr static const i32 itimer_real = 0;    /* Decrements in real time; sends SIGALRM.    */
constexpr static const i32 itimer_virtual = 1; /* Decrements in process virtual time.        */
constexpr static const i32 itimer_prof = 2;    /* Decrements in process + kernel time.       */

union sigval_t {
  i32 sival_int;
  void *sival_ptr;
};

struct sigevent_t {
  i32 sigev_notify;
  i32 sigev_signo;
  sigval_t sigev_value;
  void (*sigev_notify_function)(sigval_t);
  void *sigev_notify_attributes;
};

inline auto
nanosleep(const timespec_t &req, timespec_t &rem)
{
  return micron::syscall(SYS___nanosleep50, &req, &rem);
}

inline auto
nanosleep(const timespec_t &req)
{
  return micron::syscall(SYS___nanosleep50, &req, nullptr);
}

inline ssize_t
clock_gettime(clockid_t clc, timespec_t &tm)
{
  return micron::syscall(__sys_clock_gettime, clc, &tm);
}

inline ssize_t
clock_getres(clockid_t clc, timespec_t *res)
{
  return micron::syscall(__sys_clock_getres, clc, res);
}

inline ssize_t
clock_getres(clockid_t clc, timespec_t &res)
{
  return micron::syscall(__sys_clock_getres, clc, &res);
}

inline ssize_t
clock_settime(clockid_t clc, const timespec_t &tm)
{
  return micron::syscall(__sys_clock_settime, clc, &tm);
}

inline ssize_t
clock_nanosleep(clockid_t clock, i32 flags, timespec_t &tm, timespec_t *rmn)
{
  const auto r = micron::syscall(__sys_clock_nanosleep, clock, flags, &tm, rmn);
  return r > 0 ? -r : r;
}

inline ssize_t
clock_nanosleep(clockid_t clock, i32 flags, const timespec_t &tm)
{
  const auto r = micron::syscall(__sys_clock_nanosleep, clock, flags, &tm, nullptr);
  return r > 0 ? -r : r;
}

inline clock_t
clock(void)
{
  timespec_t tm;
  if ( clock_gettime(clock_process_cputime_id, tm) != 0 ) return static_cast<clock_t>(-1);
  const u64 ticks = static_cast<u64>(tm.tv_sec) * clocks_per_sec;
  return static_cast<clock_t>(ticks + static_cast<u64>(tm.tv_nsec) / (1000000000 / clocks_per_sec));
}

inline time64_t
time(void)
{
  timespec_t __ts{};
  if ( clock_gettime(clock_realtime, __ts) != 0 ) return static_cast<time64_t>(-1);
  return static_cast<time64_t>(__ts.tv_sec);
}

inline double
difftime(time_t t1, time_t t0)
{
  return static_cast<double>(t1) - static_cast<double>(t0);
}

inline i32
timerfd_create(clockid_t clockid, i32 flags)
{
  return static_cast<i32>(micron::syscall(SYS_timerfd_create, clockid, flags));
}

inline i32
timerfd_settime(i32 fd, i32 flags, const itimerspec_t &new_val, itimerspec_t *old_val)
{
  return static_cast<i32>(micron::syscall(__sys_timerfd_settime, fd, flags, &new_val, old_val));
}

inline i32
timerfd_settime(i32 fd, i32 flags, const itimerspec_t &new_val)
{
  return static_cast<i32>(micron::syscall(__sys_timerfd_settime, fd, flags, &new_val, nullptr));
}

inline i32
timerfd_gettime(i32 fd, itimerspec_t &cur)
{
  return static_cast<i32>(micron::syscall(__sys_timerfd_gettime, fd, &cur));
}

inline i32
timer_create(clockid_t clockid, sigevent_t *sevp, timer_t &timerid)
{
  i32 id = 0;
  const auto r = static_cast<i32>(micron::syscall(SYS_timer_create, clockid, sevp, &id));
  timerid = r < 0 ? -1 : id;
  return r;
}

inline i32
timer_create(clockid_t clockid, timer_t &timerid)
{
  return timer_create(clockid, nullptr, timerid);
}

inline i32
timer_delete(timer_t timerid)
{
  return static_cast<i32>(micron::syscall(SYS_timer_delete, timerid));
}

inline i32
timer_settime(timer_t timerid, i32 flags, const itimerspec_t &new_val, itimerspec_t *old_val)
{
  return static_cast<i32>(micron::syscall(__sys_timer_settime, timerid, flags, &new_val, old_val));
}

inline i32
timer_settime(timer_t timerid, i32 flags, const itimerspec_t &new_val)
{
  return static_cast<i32>(micron::syscall(__sys_timer_settime, timerid, flags, &new_val, nullptr));
}

inline i32
timer_gettime(timer_t timerid, itimerspec_t &cur)
{
  return static_cast<i32>(micron::syscall(__sys_timer_gettime, timerid, &cur));
}

inline i32
timer_getoverrun(timer_t timerid)
{
  return static_cast<i32>(micron::syscall(SYS_timer_getoverrun, timerid));
}

// legacy

inline i32
setitimer(i32 which, const itimerval_t &new_val, itimerval_t *old_val)
{
  return static_cast<i32>(micron::syscall(SYS___setitimer50, which, &new_val, old_val));
}

inline i32
setitimer(i32 which, const itimerval_t &new_val)
{
  return static_cast<i32>(micron::syscall(SYS___setitimer50, which, &new_val, nullptr));
}

inline i32
getitimer(i32 which, itimerval_t &cur)
{
  return static_cast<i32>(micron::syscall(SYS___getitimer50, which, &cur));
}

inline u32
alarm(u32 seconds)
{
  itimerval_t nv{};
  itimerval_t ov{};
  nv.it_value.tv_sec = static_cast<decltype(nv.it_value.tv_sec)>(seconds);
  nv.it_value.tv_usec = 0;
  nv.it_interval.tv_sec = 0;
  nv.it_interval.tv_usec = 0;
  if ( setitimer(itimer_real, nv, &ov) < 0 ) return 0;
  u32 rem = static_cast<u32>(ov.it_value.tv_sec);
  if ( (!rem && ov.it_value.tv_usec) || ov.it_value.tv_usec >= 500000 ) ++rem;
  return rem;
}

inline i32
clock_getcpuclockid(posix::pid_t pid, clockid_t &clc)
{
  if ( pid < 0 || pid >= clock_thread_cputime_id ) return ESRCH;
  const long r = micron::syscall(SYS_clock_getcpuclockid2, 1, pid, &clc);
  return static_cast<i32>(-r);
}

inline u64
timerfd_read(i32 fd)
{
  u64 count = 0;
  long r;
  do {
    r = micron::syscall(SYS_read, fd, &count, sizeof(count));
  } while ( r == -error::interrupted );
  return r == static_cast<long>(sizeof(count)) ? count : 0;
}

// legacy wall-clock
inline auto
gettimeofday(timeval_t &tv) -> i32
{
  return static_cast<i32>(micron::syscall(SYS___gettimeofday50, &tv, nullptr));
}

struct tms_t {
  clock_t tms_utime;  /* user CPU time */
  clock_t tms_stime;  /* system CPU time */
  clock_t tms_cutime; /* user CPU time of waited-for children */
  clock_t tms_cstime; /* system CPU time of waited-for children */
};

inline clock_t
times(tms_t &buf)
{
  struct { timeval_t user, system; long counters[14]; } usage{};
  auto ticks = [](timeval_t t) { return static_cast<clock_t>(t.tv_sec * clocks_per_sec + static_cast<clock_t>(t.tv_usec) * clocks_per_sec / 1000000); };
  if ( micron::syscall(SYS___getrusage50, 0, &usage) < 0 ) return static_cast<clock_t>(-1);
  buf.tms_utime = ticks(usage.user);
  buf.tms_stime = ticks(usage.system);
  if ( micron::syscall(SYS___getrusage50, -1, &usage) < 0 ) return static_cast<clock_t>(-1);
  buf.tms_cutime = ticks(usage.user);
  buf.tms_cstime = ticks(usage.system);
  timespec_t t{};
  if ( clock_gettime(clock_monotonic, t) < 0 ) return static_cast<clock_t>(-1);
  return ticks({ t.tv_sec, static_cast<int>(t.tv_nsec / 1000) });
}

inline i32
settimeofday(const timeval_t &tv)
{
  return static_cast<i32>(micron::syscall(SYS___settimeofday50, &tv, nullptr));
}

inline constexpr int time_ok = 0, time_ins = 1, time_del = 2, time_oop = 3, time_wait = 4, time_error = 5;

struct timex_t {
  u32 modes;
  long offset, freq, maxerror, esterror;
  int status;
  long constant, precision, tolerance, ppsfreq, jitter;
  int shift;
  long stabil, jitcnt, calcnt, errcnt, stbcnt;
};
static_assert(sizeof(timex_t) == 17 * sizeof(long));

inline i32
adjtimex(timex_t &tx)
{
  return static_cast<i32>(micron::syscall(SYS_ntp_adjtime, &tx));
}

inline i32
clock_adjtime(clockid_t id, timex_t &tx)
{
  return id == clock_realtime ? adjtimex(tx) : -error::op_not_supported;
}

inline i32
tai_offset()
{
  struct { timespec_t time; long maxerror, esterror, tai; int state; } ntp{};
  const auto r = micron::syscall(SYS___ntp_gettime50, &ntp);
  return static_cast<i32>(r < 0 ? r : ntp.tai);
}

inline i32
sched_rr_get_interval(posix::pid_t pid, timespec_t &ts)
{
  if ( pid ) {
    const auto r = micron::syscall(SYS_kill, pid, 0);
    if ( r < 0 ) return static_cast<i32>(r);
  }
  int ms{};
  usize size = sizeof(ms);
  const auto rc = posix::sysctlbyname("kern.sched.rtts", &ms, &size);
  if ( rc < 0 ) return static_cast<i32>(rc);
  ts = { ms / 1000, (ms % 1000) * 1000000 };
  return 0;
}

};      // namespace micron
