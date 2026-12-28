//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/tasks/coroutine/cl_sched.hpp"
#include "../../src/tasks/fork_join.hpp"
#include "../snowball/snowball.hpp"

namespace coro = micron::coro;

static micron::task<int>
leaf()
{
  co_return 1;
}

static micron::task<int>
manual()
{
  co_return 1 + co_await leaf();
}

static micron::task<int>
chain(int n)
{
  if ( !n ) co_return 0;
  co_return 1 + co_await chain(n - 1);
}

static micron::task<int>
calls()
{
  int total = 0;
  for ( int i = 0; i < 8192; ++i ) {
    int a = 0, b = 0;
    co_await coro::fork[&b, leaf]();
    co_await coro::call[&a, leaf]();
    total += a;
    total += co_await leaf();
    co_await coro::join;
    total += b;
    if ( co_await coro::cancelpoint() ) co_return -1;
  }
  auto inner = manual();
  inner.handle().resume();
  if ( !inner.done() ) co_return -2;
  co_return total + inner.result();
}

int
main()
{
  static int errors = 0;
  sb::check_callback([] { ++errors; });
  coro::start_coroutine_runtime(1);
  sb::test_case("synchronous transfers stay bounded and manual resume stays inline");
  sb::check(coro::sync_wait(calls()) == 24578);
  sb::check(coro::sync_wait(chain(4096)) == 4096);
  sb::end_test_case();
  coro::stop_coroutine_runtime();
  sb::require(errors == 0);
  return 1;
}
