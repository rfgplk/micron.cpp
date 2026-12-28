//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/tasks/coroutine/cl_sched.hpp"
#include "../snowball/snowball.hpp"

namespace coro = micron::coro;
static constexpr u32 count = 769;
static micron::atomic_token<u32> calls[count];

static micron::task<void>
record(u32 id)
{
  calls[id].fetch_add(1, micron::memory_order_relaxed);
  co_return;
}

static micron::task<bool>
fill()
{
  for ( u32 i = 0; i < count; ++i ) coro::detach(record(i));
  co_await coro::reschedule_fair();
  co_return calls[count - 1].get() == 1;
}

int
main()
{
  static int errors = 0;
  sb::check_callback([] { ++errors; });
  sb::test_case("a worker can submit several inbox capacities and yield behind them");
  coro::start_coroutine_runtime(1);
  sb::check(coro::sync_wait(fill()));
  coro::stop_coroutine_runtime();
  for ( auto &n : calls ) sb::check(n.get() == 1);
  sb::end_test_case();

  sb::test_case("shutdown drains every submission exactly once");
  for ( u32 pass = 0; pass < 8; ++pass ) {
    for ( u32 workers : { 1u, 2u, 4u } ) {
      for ( auto &n : calls ) n.store(0);
      coro::start_coroutine_runtime(workers);
      for ( u32 i = 0; i < 4; ++i ) coro::detach(fill());
      coro::stop_coroutine_runtime();
      for ( auto &n : calls ) sb::check(n.get() == 4);
    }
  }
  sb::end_test_case();
  sb::require(errors == 0);
  return 1;
}
