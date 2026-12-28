//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../bits/__arch.hpp"
#if defined(__micron_arch_wasm32)
#include "../bits/wasm/pause.hpp"
#else

#include "../errno.hpp"

#include "../bits/__pause.hpp"

#include "__cancelpoint.hpp"

#include "../bsd/__includes.hpp"
#include "../bsd/process/wait.hpp"
#include "../bsd/sys/signal.hpp"
#include "../bsd/sys/system.hpp"
#include "../bsd/sys/time.hpp"

#include "../bsd/process/signals.hpp"

#include "../io/bits.hpp"

#include "../chrono.hpp"

#include "../types.hpp"

namespace micron
{
template<umax_t L>
void
cpu_pause()
{
  timespec_t r = { L / 1000000000UL, L % 1000000000UL };

  for ( ;; ) {
    micron::__testcancel();
    if ( micron::nanosleep(r, r) != -error::interrupted ) break;
    __cpu_pause();
  }
}

inline int
__wait_for_signal(const posix::sigset_t &signals, int &received)
{
  micron::__testcancel();
  posix::sigset_t old{};
  const int blocked = posix::sigprocmask(posix::sig_block, signals, &old);
  if ( blocked < 0 ) return blocked;
  const int err = posix::sigwait(signals, received);
  const int restored = posix::sigprocmask(posix::sig_setmask, old, nullptr);
  micron::__testcancel();
  return restored < 0 ? restored : -err;
}

template<typename F, typename... Args>
inline void
pause(F f, Args... args)
{
  posix::sigset_t signals{};
  posix::sigaddset(signals, posix::sig_cont);
  int received = 0;
  if ( __wait_for_signal(signals, received) == 0 ) f(received, args...);
}

inline void
pause()
{
  micron::pause([](int) { });
}

// WAITING SECTION

// wait for pid to finish
inline int
wait(int pid)
{
  micron::__testcancel();
  int status = 0;
  int r = micron::waitpid(pid, &status, 0);
  micron::__testcancel();
  return r;
}

// wait for pid to finish
inline int
wait_thread(int tid)
{
  micron::__testcancel();
  micron::posix::siginfo_t i{};
  int r = static_cast<int>(micron::waitid(static_cast<idtype_t>(P_PID), static_cast<posix::id_t>(tid), i, exited));
  micron::__testcancel();
  return r;
}

inline int
can_wait(int tid)
{
  micron::posix::siginfo_t i{};
  if ( micron::waitid(static_cast<idtype_t>(P_PID), static_cast<posix::id_t>(tid), i, exited | nowait | nohang) < 0 ) return false;
  if ( i.si_pid == 0 ) return false;
  if ( i.si_code == posix::cld_exited or i.si_code == posix::cld_dumped or i.si_code == posix::cld_killed ) return true;
  return false;
}

inline int
try_wait_thread(int tid)
{
  int status = 0;
  return micron::waitpid(tid, &status, nohang);
}

// Wait for one of the selected signals without unblocking unrelated signals.
template<typename... Args>
inline int
await(Args... args)
{
  posix::sigset_t signals{};
  (posix::sigaddset(signals, args), ...);
  int received = 0;
  return __wait_for_signal(signals, received);
}

// SLEEPING SECTION

// NOTE: steady_clock, not system_clock<>
inline void
spin_for(fduration_t timeout)
{
  auto start = micron::steady_clock::now();
  for ( ;; ) {
    if ( (micron::steady_clock::now() - start >= timeout) ) break;
    __cpu_pause();
  }
}

inline void
wait_for(fduration_t timeout)
{
  auto start = micron::steady_clock::now();
  for ( ;; ) {
    if ( (micron::steady_clock::now() - start >= timeout) ) break;
    // since its a ms dt
    cpu_pause<1000>();
  }
}

inline void
sleep_duration(const fduration_t s)
{
  timespec_t r, rmn;

  // clamp negatives to 0; a negative duration would otherwise yield a negative tv_nsec and EINVAL-spin.
  const auto total_ms = s < static_cast<micron::fduration_t>(0) ? static_cast<micron::fduration_t>(0) : s;

  const auto seconds = static_cast<time64_t>(total_ms / 1000.0);
  r.tv_sec = static_cast<decltype(r.tv_sec)>(seconds);

  const auto frac_ms = total_ms - static_cast<micron::fduration_t>(seconds) * 1000.0;

  r.tv_nsec = static_cast<long>(frac_ms * 1'000'000.0);
  for ( ;; ) {
    micron::__testcancel();
    if ( micron::nanosleep(r, rmn) != -error::interrupted ) break;
    r = rmn;
    __cpu_pause();
  }
}

// in seconds
inline void
ssleep(const umax_t s)
{
  timespec_t r, rmn;
  r.tv_sec = static_cast<decltype(r.tv_sec)>(s);
  r.tv_nsec = 0;
  for ( ;; ) {
    micron::__testcancel();
    if ( micron::nanosleep(r, rmn) != -error::interrupted ) break;
    r = rmn;
    __cpu_pause();
  }
}

// in milliseconds
inline void
sleep_for(umax_t ms)
{
  timespec_t r;
  r.tv_sec = static_cast<decltype(r.tv_sec)>(ms / 1000);
  r.tv_nsec = (ms % 1000) * 1000000UL;

  for ( ;; ) {
    micron::__testcancel();
    if ( micron::nanosleep(r, r) != -error::interrupted ) break;
    __cpu_pause();
  }
}

// in milliseconds
inline void
sleep(ulong_t ms)
{
  timespec_t r;
  r.tv_sec = static_cast<decltype(r.tv_sec)>(ms / 1000);
  r.tv_nsec = (ms % 1000) * 1000000UL;

  for ( ;; ) {
    micron::__testcancel();
    if ( micron::nanosleep(r, r) != -error::interrupted ) break;
    __cpu_pause();
  }
}

// in nanoseconds
inline void
sleep_nano(umax_t ns)
{
  timespec_t r;
  r.tv_sec = static_cast<decltype(r.tv_sec)>(ns / 1000000000UL);
  r.tv_nsec = ns % 1000000000UL;

  for ( ;; ) {
    micron::__testcancel();
    if ( micron::nanosleep(r, r) != -error::interrupted ) break;
    __cpu_pause();
  }
}

};      // namespace micron

#endif      // __micron_arch_wasm32
