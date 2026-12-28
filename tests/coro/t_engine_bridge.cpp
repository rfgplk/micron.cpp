//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/tasks/coroutine/cl_sched.hpp"
#include "../snowball/snowball.hpp"

namespace coro = micron::coro;

static micron::task<void>
pause_once()
{
  co_await coro::sleep_for_ms(1);
}

static micron::task<int>
nested(int depth)
{
  if ( !depth ) {
    coro::sync_wait(pause_once());
    co_return 3;
  }
  auto *original = micron::fiber::current();
  int child = coro::sync_wait(nested(depth - 1));
  if ( original != micron::fiber::current() ) co_return -99;
  co_await coro::reschedule_fair();
  co_return child + 2;
}

#if defined(__micron_exceptions)
static micron::task<int>
fail()
{
  co_await coro::reschedule();
  throw 8;
}

static micron::task<void>
fail_void()
{
  co_await coro::reschedule();
  throw 9;
}

template<class Fn>
static bool
raises(Fn fn)
{
  try {
    fn();
  } catch ( ... ) {
    return true;
  }
  return false;
}
#endif

int
main()
{
  static int errors = 0;
  sb::check_callback([] { ++errors; });
  sb::test_case("nested waits drive the scheduler and preserve the waiting stack");
  for ( u32 workers : { 1u, 3u } ) {
    coro::start_coroutine_runtime(workers);
    for ( int depth = 1; depth <= 5; ++depth ) {
      sb::check(coro::sync_wait(nested(depth)) == 3 + depth * 2);
      sb::check(coro::schedule(nested(depth)).get() == 3 + depth * 2);
    }
    coro::stop_coroutine_runtime();
  }
  sb::end_test_case();
#if defined(__micron_exceptions)
  sb::test_case("task failures reach waiting callers and futures");
  coro::start_coroutine_runtime(1);
  sb::check(raises([] { (void)coro::sync_wait(fail()); }));
  sb::check(raises([] { coro::sync_wait(fail_void()); }));
  sb::check(raises([] { (void)coro::schedule(fail()).get(); }));
  sb::check(raises([] { coro::schedule(fail_void()).get(); }));
  sb::check(raises([] { (void)coro::sync_wait(micron::task<int>{}); }));
  sb::check(raises([] { coro::schedule(micron::task<void>{}).get(); }));
  sb::check(raises([] { coro::detach(micron::task<void>{}); }));
  sb::check(coro::sync_wait(nested(2)) == 7);
  coro::stop_coroutine_runtime();
  sb::end_test_case();
#endif
  sb::require(errors == 0);
  return 1;
}
