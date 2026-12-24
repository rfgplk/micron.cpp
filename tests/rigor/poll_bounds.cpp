//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/linux/io.hpp"
#include "../../src/linux/poll.hpp"

namespace mc = micron;
namespace px = micron::posix;

static_assert(sizeof(mc::pollfd) == 8);
#if defined(__micron_arch_x86_any)
static_assert(sizeof(mc::epoll_event) == 12);
#else
static_assert(sizeof(mc::epoll_event) == 16);
#endif

int
main()
{
  if ( mc::poll_for(nullptr, 0, 0) != 0 || mc::poll_for(nullptr, 1, 0) != -EFAULT ) return 6;
  auto unused = mc::make_poll(px::invalid_fd);
  if ( unused.fd != -1 || mc::poll_nowait(unused) != 0 || unused.revents ) return 6;
  mc::epoll_handle invalid = mc::epoll_handle::legacy(0);
  if ( invalid.valid() || invalid.fd() != -EINVAL ) return 6;

  mc::epoll_handle ep(true);
  if ( !ep.valid() ) return 6;
  mc::epoll_event events[1]{};
  if ( ep.wait(events, 0) != 0 || mc::epoll_wait_for(ep.fd(), events, 0) != 0 ) return 6;

  const int a = px::eventfd(1, px::efd_cloexec);
  const int b = px::eventfd(2, px::efd_cloexec);
  if ( a < 0 || b < 0 || ep.add(a) || ep.add(b) ) return 6;
  if ( ep.wait(events, 100) != 1 || !mc::epoll_readable(events[0]) ) return 6;
  if ( mc::epoll_wait_for(ep.fd(), events, 100) != 1 || !mc::epoll_readable(events[0]) ) return 6;

  mc::epoll_event both[2]{};
  mc::epoll_event *p = both;
  if ( ep.wait(p, 2) != 2 || mc::epoll_wait_for(ep.fd(), p, 2) != 2 ) return 6;
  if ( ep.wait(p, 1, 0) != 1 || mc::epoll_wait_for(ep.fd(), p, 1, 0) != 1 ) return 6;
  if ( ep.remove(a) || ep.remove(b) || px::close(a) || px::close(b) ) return 6;
  return 1;
}
