//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/tasks/tasks.hpp"
#include "../snowball/snowball.hpp"

namespace coro = micron::coro;

static micron::task<int>
participant(int id, coro::manual_reset_event *gate)
{
  if ( gate ) co_await *gate;
  co_return id;
}

static micron::task<usize>
race(micron::futex_future<int> *futs, usize n)
{
  i32 r = co_await coro::when_any(futs, n);
  co_return (r < 0) ? n : static_cast<usize>(r);
}

int
main()
{
  sb::test_case("when_any selects the only ready index and leaves every result readable");
  for ( u32 workers : { 1u, 4u } ) {
    coro::start_coroutine_runtime(workers);
    for ( int winner : { 0, 3, 7 } ) {
      coro::manual_reset_event gate;
      micron::futex_future<int> futs[8];
      for ( int i = 0; i < 8; ++i ) futs[i] = coro::schedule(participant(i, i == winner ? nullptr : &gate));
      const usize w = coro::sync_wait(race(futs, 8));
      gate.set();
      sb::require(w == static_cast<usize>(winner));
      for ( int i = 0; i < 8; ++i ) sb::require(futs[i].get() == i);
    }
    coro::stop_coroutine_runtime();
  }
  sb::end_test_case();
  return 1;
}
