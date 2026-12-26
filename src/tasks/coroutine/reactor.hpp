//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once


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

struct __io_wait {
  int queue = -1;
  posix::pollfd event;

  __io_wait(int fd, i16 mask) : event{ fd, mask, 0 } { __io_pending.fetch_add(1, memory_order_acq_rel); }
  ~__io_wait()
  {
    if ( queue >= 0 ) micron::syscall(SYS_close, queue);
    __io_pending.sub_fetch(1, memory_order_acq_rel);
  }

  i32 ready()
  {
    if ( event.fd < 0 ) return -error::bad_fd;
    // Poll first to avoid allocating a queue for ready descriptors and regular files.
    if ( queue < 0 ) {
      int r = posix::poll(event, 1, 0);
      if ( r != 0 ) return r < 0 ? r : event.revents;
      queue = posix::kqueue();
      if ( queue < 0 ) return queue;
      posix::kevent_t changes[2]{};
      int n = 0;
      for ( int mask : { posix::poll_in, posix::poll_out } ) {
        if ( !(event.events & mask) ) continue;
        auto &ev = changes[n++];
        ev.ident = event.fd;
        ev.filter = mask == posix::poll_in ? posix::evfilt_read : posix::evfilt_write;
        ev.flags = posix::ev_add;
      }
      if ( !n ) return -error::invalid_arg;
      r = posix::kevent(queue, changes, n, nullptr, 0);
      if ( r < 0 ) return r;
    }
    const timespec_t zero{};
    posix::kevent_t ev{};
    const int r = posix::kevent(queue, nullptr, 0, &ev, 1, &zero);
    if ( r <= 0 ) return r;
    if ( ev.flags & posix::ev_error ) return -static_cast<int>(ev.data);
    int flags = ev.filter == posix::evfilt_read ? posix::poll_in : posix::poll_out;
    if ( ev.flags & posix::ev_eof ) flags |= posix::poll_hangup;
    return flags;
  }
};
}      // namespace micron::coro
