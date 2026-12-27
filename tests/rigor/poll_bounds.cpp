//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/bsd/io.hpp"
#include "../../src/bsd/poll.hpp"

namespace mc = micron;
namespace px = micron::posix;

static_assert(sizeof(mc::pollfd) == 8);
static_assert(sizeof(mc::kevent_t) == (sizeof(void *) == 4 ? 60 : 72));

int
main()
{
  if ( mc::poll_for(nullptr, 0, 0) != 0 || mc::poll_for(nullptr, 1, 0) != -EFAULT ) return 6;
  auto unused = mc::make_poll(px::invalid_fd);
  if ( unused.fd != -1 || mc::poll_nowait(unused) != 0 || unused.revents ) return 6;
  mc::kqueue_handle queue;
  if ( queue.fd() < 0 ) return 6;
  mc::kevent_t events[2]{};
  const mc::timespec_t zero{}, timeout{ 0, 100000000 };
  if ( queue.wait(events, 1, &zero) != 0 ) return 6;
  const int a = px::eventfd(1, px::efd_cloexec);
  const int b = px::eventfd(2, px::efd_cloexec);
  if ( a < 0 || b < 0 ) return 6;
  if ( queue.change(a, px::evfilt_read, px::ev_add) || queue.change(b, px::evfilt_read, px::ev_add) ) return 6;
  if ( queue.wait(events, 1, &timeout) != 1 || events[0].filter != px::evfilt_read ) return 6;
  if ( queue.wait(events, 2, &timeout) != 2 || events[0].ident == events[1].ident ) return 6;
  if ( queue.change(a, px::evfilt_read, px::ev_delete) || queue.change(b, px::evfilt_read, px::ev_delete) ) return 6;
  if ( queue.wait(events, 2, &zero) || px::close(a) || px::close(b) ) return 6;
  return 1;
}
