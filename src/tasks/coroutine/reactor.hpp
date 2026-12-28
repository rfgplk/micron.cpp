//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once


#include "../../bsd/sys/fcntl.hpp"
#include "../../bsd/sys/poll.hpp"
#include "../../atomic/atomic.hpp"

namespace micron::coro
{
inline micron::atomic_token<u64> __io_pending{ 0 };

inline u64
io_pending() noexcept
{
  return __io_pending.get(memory_order_acquire);
}

// One queue per scheduler. A user event interrupts a timed kevent when a
// worker inserts an earlier deadline. Kernel events never hold frame pointers.
inline int __timer_queue = -1;

inline void
__open_timer_queue() noexcept
{
  const int fd = static_cast<int>(micron::syscall(SYS_kqueue1, posix::o_cloexec));
  if ( fd < 0 ) return;
  posix::kevent_t user{};
  user.filter = posix::evfilt_user;
  user.flags = posix::ev_add | posix::ev_clear;
  if ( posix::kevent(fd, &user, 1, nullptr, 0) < 0 ) {
    micron::syscall(SYS_close, fd);
    return;
  }
  __timer_queue = fd;
}

struct __io_wait {
  posix::pollfd event;

  __io_wait(int fd, i16 mask) : event{ fd, mask, 0 } { __io_pending.fetch_add(1, memory_order_acq_rel); }
  __io_wait(const __io_wait &) = delete;
  __io_wait &operator=(const __io_wait &) = delete;
  ~__io_wait() { __io_pending.sub_fetch(1, memory_order_acq_rel); }

  i32 ready() noexcept
  {
    if ( event.fd < 0 ) return -error::bad_fd;
    const int r = posix::poll(event, 1, 0);
    if ( r <= 0 ) return r;
    return event.revents & posix::poll_invalid ? -error::bad_fd : event.revents;
  }

  bool arm() const noexcept
  {
    if ( __timer_queue < 0 || event.fd < 0 ) return false;
    posix::kevent_t changes[2]{};
    int n = 0;
    constexpr int masks[] = { posix::poll_in | posix::poll_read_normal, posix::poll_out };
    for ( int mask : masks ) {
      if ( !(event.events & mask) ) continue;
      auto &ev = changes[n++];
      ev.ident = static_cast<uintptr_t>(event.fd);
      ev.filter = mask == posix::poll_out ? posix::evfilt_write : posix::evfilt_read;
      ev.flags = posix::ev_add | posix::ev_oneshot;
    }
    return n && posix::kevent(__timer_queue, changes, n, nullptr, 0) == 0;
  }

  bool matches(const posix::kevent_t *events, int count) const noexcept
  {
    for ( int i = 0; i < count; ++i ) {
      if ( events[i].ident != static_cast<uintptr_t>(event.fd) ) continue;
      if ( events[i].filter == posix::evfilt_read && (event.events & (posix::poll_in | posix::poll_read_normal)) ) return true;
      if ( events[i].filter == posix::evfilt_write && (event.events & posix::poll_out) ) return true;
    }
    return false;
  }
};
}      // namespace micron::coro
