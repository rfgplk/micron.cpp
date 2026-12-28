//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/tasks/coroutine/cl_sched.hpp"
#include "../snowball/snowball.hpp"

namespace coro = micron::coro;

static micron::task<int>
select_index(micron::futex_future<int> *futures, usize count)
{
  co_return co_await coro::when_any(futures, count);
}

static micron::task<int>
read_value(micron::futex_future<int> &future)
{
  co_return co_await future;
}

static micron::task<void>
wait_void(micron::futex_future<void> &future)
{
  co_await future;
}

int
main()
{
  static int errors = 0;
  sb::check_callback([] { ++errors; });
  sb::test_case("a pending await keeps its shared state alive after the future is moved away");
  {
    auto wait = [] {
      micron::futex_promise<int> promise;
      auto future = promise.get_future();
      auto task = read_value(future);
      task.handle().resume();
      future = {};
      promise.set_value(89);
      return task;
    }();
    sb::check(wait.done() && wait.result() == 89);
  }
  sb::end_test_case();

  sb::test_case("abandoned future waiters leave other registrations intact");
  for ( bool first : { false, true } ) {
    micron::futex_promise<int> promise;
    auto future = promise.get_future();
    auto pick = select_index(&future, 1);
    if ( first ) pick.handle().resume();
    {
      auto task = read_value(future);
      task.handle().resume();
      if ( !first ) pick.handle().resume();
      sb::check(!task.done() && !pick.done());
    }
    promise.set_value(43);
    sb::check(pick.done() && pick.result() == 0);
    sb::check(future.get() == 43);
  }
  {
    micron::futex_promise<void> promise;
    auto future = promise.get_future();
    {
      auto task = wait_void(future);
      task.handle().resume();
    }
    promise.set_value();
    future.get();
  }
  sb::end_test_case();

  sb::test_case("destroying a suspended selector does not consume any future");
  {
    micron::futex_promise<int> a, b;
    micron::futex_future<int> futures[] = { a.get_future(), b.get_future() };
    {
      auto pick = select_index(futures, 2);
      pick.handle().resume();
    }
    a.set_value(1);
    b.set_value(2);
    sb::check(futures[0].get() == 1 && futures[1].get() == 2);
  }
  sb::end_test_case();

  sb::test_case("empty selection has no winner and invalid ranges fail before registration");
  coro::start_coroutine_runtime(1);
  sb::check(coro::sync_wait(select_index(nullptr, 0)) == -1);
#if defined(__micron_exceptions)
  for ( usize count : { usize{ 1 }, ~usize{ 0 } } ) {
    bool raised = false;
    try {
      (void)coro::sync_wait(select_index(nullptr, count));
    } catch ( ... ) {
      raised = true;
    }
    sb::check(raised);
  }
#endif
  coro::stop_coroutine_runtime();
  sb::end_test_case();
  sb::require(errors == 0);
  return 1;
}
