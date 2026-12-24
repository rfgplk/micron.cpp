//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../errno.hpp"      // error::interrupted
#include "../../except.hpp"
#include "../../chrono/clock.hpp"
#include "../sys/poll.hpp"
#include "../sys/time.hpp"

namespace micron
{

template<system_clocks C = system_clocks::monotonic> class timerfd_t
{
  static constexpr timespec_t
  __to_timespec(fduration_t value, unit u) noexcept
  {
    fduration_t scale = 1;
    switch ( u ) {
    case unit::nanoseconds:
    case unit::microseconds:
    case unit::milliseconds:
      scale = static_cast<i32>(u);
      break;
    case unit::seconds:
    case unit::minutes:
    case unit::hours:
    case unit::days:
      value *= static_cast<i32>(u);
      break;
    default:
      return { -1, 0 };
    }

    // Reject NaNs and overflow before converting to time_t, also under -ffast-math.
    const auto seconds = value / scale;
    if ( value < 0 || (__builtin_bit_cast(u64, seconds) & 0x7fffffffffffffffULL) >= __builtin_bit_cast(u64, 0x1p63) ) return { -1, 0 };
    timespec_t ts{ static_cast<time_t>(seconds), 0 };
    const auto ns = (value - static_cast<fduration_t>(ts.tv_sec) * scale) * (1'000'000'000.0 / scale);
    if ( ns >= 999'999'999.5 )
      ++ts.tv_sec;
    else if ( ns > 0 )
      ts.tv_nsec = static_cast<long>(ns + 0.5);
    return ts;
  }

  explicit timerfd_t(int flags) : fd(micron::timerfd_create(static_cast<clockid_t>(C), flags)), current{}
  {
    if ( fd < 0 ) exc<except::runtime_error>("micron::timerfd_t failed to create timerfd");
  }

public:
  int fd;
  itimerspec_t current;

  ~timerfd_t()
  {
    if ( fd >= 0 ) micron::syscall(SYS_close, fd);
  }

  timerfd_t() : timerfd_t(tfd_cloexec) { }

  static timerfd_t
  nonblocking()
  {
    return timerfd_t(tfd_cloexec | tfd_nonblock);
  }

  timerfd_t(const timerfd_t &) = delete;
  timerfd_t &operator=(const timerfd_t &) = delete;

  timerfd_t(timerfd_t &&o) noexcept : fd(o.fd), current(o.current)
  {
    o.fd = -1;
    o.current = {};
  }

  timerfd_t &
  operator=(timerfd_t &&o) noexcept
  {
    if ( this == &o ) return *this;
    if ( fd >= 0 ) micron::syscall(SYS_close, fd);
    fd = o.fd;
    current = o.current;
    o.fd = -1;
    o.current = {};
    return *this;
  }

  inline __attribute__((always_inline)) void
  arm(fduration_t interval, unit u = unit::milliseconds)
  {
    const timespec_t ts = __to_timespec(interval, u);
    arm(itimerspec_t{ ts, ts });
  }

  inline __attribute__((always_inline)) void
  arm(fduration_t initial, unit iu, fduration_t interval, unit u)
  {
    arm(itimerspec_t{ __to_timespec(interval, u), __to_timespec(initial, iu) });
  }

  inline __attribute__((always_inline)) void
  arm(const itimerspec_t &spec, int flags = 0)
  {
    if ( micron::timerfd_settime(fd, flags, spec) != 0 ) {
      exc<except::runtime_error>("micron::timerfd_t::arm failed");
      return;
    }
    current = spec;
  }

  inline __attribute__((always_inline)) void
  arm_once(fduration_t delay, unit u = unit::milliseconds)
  {
    arm(itimerspec_t{ {}, __to_timespec(delay, u) });
  }

  inline __attribute__((always_inline)) void
  arm_abs(const timespec_t &abs_expiry, const timespec_t &interval = { 0, 0 })
  {
    arm(itimerspec_t{ interval, abs_expiry }, tfd_timer_abstime);
  }

  inline __attribute__((always_inline)) void
  disarm()
  {
    arm(itimerspec_t{});
  }

  inline __attribute__((always_inline)) unsigned long long
  wait() const
  {
    unsigned long long count = 0;
    long r;
    do {
      r = micron::syscall(SYS_read, fd, &count, sizeof(count));
    } while ( r == -static_cast<long>(error::interrupted) );      // retry EINTR rather than throwing
    if ( r != static_cast<long>(sizeof(count)) ) exc<except::runtime_error>("micron::timerfd_t::wait read failed");
    return count;
  }

  inline __attribute__((always_inline)) unsigned long long
  try_wait(bool &ok) const noexcept
  {
    unsigned long long count = 0;
    posix::pollfd pfd{ fd, posix::poll_in, 0 };
    ok = false;
    if ( posix::poll(pfd, 1, 0) <= 0 || !(pfd.revents & posix::poll_in) ) return 0;
    long r = micron::syscall(SYS_read, fd, &count, sizeof(count));
    ok = (r == static_cast<long>(sizeof(count)));
    return ok ? count : 0ULL;
  }

  inline itimerspec_t
  gettime() const
  {
    itimerspec_t spec{};
    if ( micron::timerfd_gettime(fd, spec) != 0 ) exc<except::runtime_error>("micron::timerfd_t::gettime failed");
    return spec;
  }

  template<unit U = unit::milliseconds>
  inline fduration_t
  remaining() const
  {
    itimerspec_t spec = gettime();
    return __impl::delta_to_unit<U>(spec.it_value.tv_sec, spec.it_value.tv_nsec);
  }

  inline bool
  armed() const noexcept
  {
    itimerspec_t spec{};
    if ( micron::timerfd_gettime(fd, spec) != 0 ) return false;
    return spec.it_value.tv_sec != 0 || spec.it_value.tv_nsec != 0;
  }

  inline
  operator int() const noexcept
  {
    return fd;
  }
};

using realtime_timerfd_t = timerfd_t<system_clocks::realtime>;
using monotonic_timerfd_t = timerfd_t<system_clocks::monotonic>;
using boottime_timerfd_t = timerfd_t<system_clocks::since_boot>;

};      // namespace micron
