//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../io/bits.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

#include "sys/poll.hpp"
#include "sys/signal.hpp"
#include "sys/time.hpp"

namespace micron
{
using pollfd = posix::pollfd;
using sigset_t = posix::sigset_t;
using nfds_t = posix::nfds_t;

template<i32 Events = posix::poll_in>
inline pollfd
make_poll(const io::fd_t &hnd)
{
  pollfd pfd{};
  pfd.fd = hnd.fd;
  pfd.events = static_cast<i16>(Events);
  return pfd;
}

template<i32 Events = posix::poll_in>
inline pollfd
make_poll(i32 raw_fd)
{
  pollfd pfd{};
  pfd.fd = raw_fd;
  pfd.events = static_cast<i16>(Events);
  return pfd;
}

inline pollfd
make_poll(const io::fd_t &hnd, i32 events)
{
  pollfd pfd{};
  pfd.fd = hnd.fd;
  pfd.events = static_cast<i16>(events);
  return pfd;
}

inline pollfd
make_poll(i32 raw_fd, i32 events)
{
  pollfd pfd{};
  pfd.fd = raw_fd;
  pfd.events = static_cast<i16>(events);
  return pfd;
}

inline pollfd
make_poll_rw(const io::fd_t &hnd)
{
  return make_poll(hnd, posix::poll_in | posix::poll_out);
}

inline pollfd
make_poll_rw(i32 raw_fd)
{
  return make_poll(raw_fd, posix::poll_in | posix::poll_out);
}

template<usize N>
inline void
make_poll(const io::fd_t (&handles)[N], pollfd (&out)[N], i32 events = posix::poll_in)
{
  for ( usize i = 0; i < N; ++i ) out[i] = make_poll(handles[i], events);
}

template<usize N>
inline void
make_poll(const i32 (&fds)[N], pollfd (&out)[N], i32 events = posix::poll_in)
{
  for ( usize i = 0; i < N; ++i ) out[i] = make_poll(fds[i], events);
}

inline i32
poll_for(pollfd &pfd, i32 timeout_ms)
{
  return posix::poll(pfd, 1, timeout_ms);
}

inline i32
poll_for(pollfd &pfd)
{
  return posix::poll(pfd, 1, -1);
}

inline i32
poll_nowait(pollfd &pfd)
{
  return posix::poll(pfd, 1, 0);
}

template<usize N>
inline i32
poll_for(pollfd (&pfds)[N], i32 timeout_ms)
{
  return posix::poll(pfds[0], static_cast<nfds_t>(N), timeout_ms);
}

template<usize N>
inline i32
poll_for(pollfd (&pfds)[N])
{
  return posix::poll(pfds[0], static_cast<nfds_t>(N), -1);
}

template<usize N>
inline i32
poll_nowait(pollfd (&pfds)[N])
{
  return posix::poll(pfds[0], static_cast<nfds_t>(N), 0);
}

inline i32
poll_for(pollfd *pfds, nfds_t count, i32 timeout_ms)
{
  return posix::__poll_array(pfds, count, timeout_ms);
}

inline i32
poll_for(pollfd *pfds, nfds_t count)
{
  return posix::__poll_array(pfds, count, -1);
}

inline i32
poll_for(pollfd &pfd, i32 timeout_ms, sigset_t &mask)
{
  return posix::ppoll(pfd, 1, timeout_ms, mask);
}

template<usize N>
inline i32
poll_for(pollfd (&pfds)[N], i32 timeout_ms, sigset_t &mask)
{
  return posix::ppoll(pfds[0], static_cast<nfds_t>(N), timeout_ms, mask);
}

inline bool
poll_readable(const pollfd &pfd)
{
  return pfd.revents & posix::poll_in;
}

inline bool
poll_writable(const pollfd &pfd)
{
  return pfd.revents & posix::poll_out;
}

inline bool
poll_errored(const pollfd &pfd)
{
  return pfd.revents & posix::poll_error;
}

inline bool
poll_hungup(const pollfd &pfd)
{
  return pfd.revents & posix::poll_hangup;
}

inline bool
poll_invalid(const pollfd &pfd)
{
  return pfd.revents & posix::poll_invalid;
}

inline bool
poll_priority(const pollfd &pfd)
{
  return pfd.revents & posix::poll_pri;
}

inline bool
poll_ok(const pollfd &pfd)
{
  return (pfd.revents & (posix::poll_error | posix::poll_hangup | posix::poll_invalid)) == 0 && pfd.revents != 0;
}

using posix::kevent;
using posix::kevent_t;
using posix::kqueue;

class kqueue_handle
{
  int fd_ = kqueue();

public:
  kqueue_handle() = default;
  kqueue_handle(const kqueue_handle &) = delete;
  kqueue_handle &operator=(const kqueue_handle &) = delete;

  kqueue_handle(kqueue_handle &&o) noexcept : fd_(o.fd_) { o.fd_ = -1; }

  ~kqueue_handle()
  {
    if ( fd_ >= 0 ) micron::syscall(SYS_close, fd_);
  }

  int fd() const noexcept { return fd_; }

  int
  change(uintptr_t id, i16 filter, u16 flags, u32 fflags = 0, i64 data = 0, void *cookie = nullptr) const noexcept
  {
    const kevent_t ev{ id, static_cast<u32>(filter), flags, fflags, data, cookie, {} };
    return fd_ < 0 ? fd_ : kevent(fd_, &ev, 1, nullptr, 0);
  }

  int
  wait(kevent_t *events, int capacity, const timespec_t *timeout = nullptr) const noexcept
  {
    return fd_ < 0 ? fd_ : kevent(fd_, nullptr, 0, events, capacity, timeout);
  }
};
}      // namespace micron
