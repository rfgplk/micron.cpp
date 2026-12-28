//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#ifndef MICRON_CORO_URING
#define MICRON_CORO_URING
#endif

#include "../../src/tasks/coroutine/cl_sched.hpp"
#include "../snowball/snowball.hpp"

namespace coro = micron::coro;

int
main()
{
  static int errors = 0;
  sb::check_callback([] { ++errors; });
  coro::engine engine;
  coro::__frame_base frame;
  auto &ring = coro::__io_fb;

  sb::test_case("only an armed operation resumes on a completion");
  for ( auto phase : { coro::__io_st_submitted, coro::__io_st_suspended, coro::__io_st_abandoned } ) {
    coro::__io_op op;
    op.__f = &frame;
    op.__ring = &ring;
    op.__st.store(phase);
    ring.__pending.store(1);
    micron::uring::cqe c{};
    c.user_data = micron::uring::__ptr64(&op);
    c.res = -125;
    engine.__dispatch_cqe(ring, c);
    sb::check(op.__res == -125);
    sb::check(ring.__pending.get() == (phase == coro::__io_st_submitted ? 1u : 0u));
    if ( phase == coro::__io_st_suspended ) {
      coro::__frame_base *p = nullptr;
      sb::check(op.__st.get() == coro::__io_st_resumed);
      sb::check(engine.inbox.pop(p) && p == &frame);
    } else {
      sb::check(op.__st.get() == coro::__io_st_done_early);
    }
    sb::check(engine.inbox.empty());
  }
  sb::end_test_case();
  sb::require(errors == 0);
  return 1;
}
