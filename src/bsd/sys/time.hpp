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

namespace micron
{
/* Bits in the third argument to `waitpid'.  */
constexpr static const i32 nohang = 1;   /* Don't block waiting.  */
constexpr static const i32 untraced = 2; /* Report status of stopped children.  */
/* Bits in the fourth argument to `waitid'.  */
constexpr static const i32 stopped = 2;                                /* Report stopped child (same as WUNTRACED). */
constexpr static const i32 exited = 16;                                 /* Report dead child.  */
constexpr static const i32 continued = 4;                              /* Report continued child.  */
constexpr static const i32 nowait = 8;                        /* Don't reap, just poll status.  */
constexpr static const clock_t clocks_per_sec = 128;
constexpr static const i32 clock_realtime = 0;
/* Monotonic system-wide clock.  */
inline constexpr i32 clock_uptime = 5;
constexpr static const i32 clock_monotonic = 4;
/* High-resolution timer from the CPU.  */
constexpr static const i32 clock_process_cputime_id = 15;
/* Thread-specific CPU-time clock.  */
constexpr static const i32 clock_thread_cputime_id = 14;
inline constexpr i32 clock_monotonic_precise = 11;
// Compatibility spelling. FreeBSD offers a precise monotonic clock.
inline constexpr i32 clock_monotonic_raw = clock_monotonic_precise;
/* Identifier for system-wide realtime clock, updated only on ticks.  */
constexpr static const i32 clock_realtime_coarse = 10;
/* Monotonic system-wide clock, updated only on ticks.  */
constexpr static const i32 clock_monotonic_coarse = 12;
/* Monotonic system-wide clock that includes time spent in suspension.  */
constexpr static const i32 clock_boottime = __micron_freebsd_major < 15 ? 5 : 4;
/* Like clock_realtime but in International Atomic Time.  */
constexpr static const i32 clock_tai = 16;
constexpr static const i32 timer_abstime = 1;

/* Flags for timerfd_create.  */
constexpr static const i32 tfd_cloexec = 0x100000; /* Set close-on-exec flag.  */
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
  posix::time_t tv_sec;
  posix::suseconds_t tv_usec;
};

struct timespec_t {
  posix::time_t tv_sec;
  slong_t tv_nsec; /* Nanoseconds.  */
};

constexpr long __sys_clock_gettime = SYS_clock_gettime;
constexpr long __sys_clock_settime = SYS_clock_settime;
constexpr long __sys_clock_getres = SYS_clock_getres;
constexpr long __sys_clock_nanosleep = SYS_clock_nanosleep;
constexpr long __sys_timerfd_settime = SYS_timerfd_settime;
constexpr long __sys_timerfd_gettime = SYS_timerfd_gettime;
constexpr long __sys_timer_settime = SYS_ktimer_settime;
constexpr long __sys_timer_gettime = SYS_ktimer_gettime;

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
  long __extra[8];
};

inline auto
nanosleep(const timespec_t &req, timespec_t &rem)
{
  return micron::syscall(SYS_nanosleep, &req, &rem);
}

inline auto
nanosleep(const timespec_t &req)
{
  return micron::syscall(SYS_nanosleep, &req, nullptr);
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
  const auto r = static_cast<i32>(micron::syscall(SYS_ktimer_create, clockid, sevp, &id));
  timerid = r < 0 ? nullptr : reinterpret_cast<timer_t>(static_cast<uintptr_t>(id));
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
  return static_cast<i32>(micron::syscall(SYS_ktimer_delete, timerid));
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
  return static_cast<i32>(micron::syscall(SYS_ktimer_getoverrun, timerid));
}

// legacy

inline i32
setitimer(i32 which, const itimerval_t &new_val, itimerval_t *old_val)
{
  return static_cast<i32>(micron::syscall(SYS_setitimer, which, &new_val, old_val));
}

inline i32
setitimer(i32 which, const itimerval_t &new_val)
{
  return static_cast<i32>(micron::syscall(SYS_setitimer, which, &new_val, nullptr));
}

inline i32
getitimer(i32 which, itimerval_t &cur)
{
  return static_cast<i32>(micron::syscall(SYS_getitimer, which, &cur));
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
  const long r = micron::syscall(SYS_clock_getcpuclockid2, static_cast<posix::id_t>(pid), 0, &clc);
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
  return static_cast<i32>(micron::syscall(SYS_gettimeofday, &tv, nullptr));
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
  auto ticks = [](timeval_t t) {
    const u64 whole = static_cast<u64>(t.tv_sec) * clocks_per_sec;
    return static_cast<clock_t>(whole + static_cast<u64>(t.tv_usec) * clocks_per_sec / 1000000);
  };
  if ( micron::syscall(SYS_getrusage, 0, &usage) < 0 ) return static_cast<clock_t>(-1);
  buf.tms_utime = ticks(usage.user);
  buf.tms_stime = ticks(usage.system);
  if ( micron::syscall(SYS_getrusage, -1, &usage) < 0 ) return static_cast<clock_t>(-1);
  buf.tms_cutime = ticks(usage.user);
  buf.tms_cstime = ticks(usage.system);
  timespec_t t{};
  if ( clock_gettime(clock_monotonic, t) < 0 ) return static_cast<clock_t>(-1);
  return ticks({t.tv_sec, t.tv_nsec / 1000});
}

inline i32
settimeofday(const timeval_t &tv)
{
  return static_cast<i32>(micron::syscall(SYS_settimeofday, &tv, nullptr));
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
  const auto r = micron::syscall(SYS_ntp_gettime, &ntp);
  return static_cast<i32>(r < 0 ? r : ntp.tai);
}

inline i32
sched_rr_get_interval(posix::pid_t pid, timespec_t &ts)
{
  return static_cast<i32>(micron::syscall(SYS_sched_rr_get_interval, pid, &ts));
}

};      // namespace micron
