//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/thread/coroutine/executor.hpp"
#include "../../src/tasks/tasks.hpp"

#include "../snowball/snowball.hpp"

namespace coro = micron::coro;

namespace
{

micron::task<u64>
dispatch(u32 index, micron::atomic_token<u32> *visits)
{
  visits->fetch_add(1, micron::memory_order_relaxed);
  co_await coro::reschedule();
  co_return (static_cast<u64>(index) << 32) | (index ^ 0xbafed00du);
}

void
roundtrip(u32 workers)
{
  constexpr u32 count = 513;
  micron::task<u64> roots[count];
  micron::atomic_token<u32> visits{ 0 };
  coro::start_coroutine_runtime(workers);
  {
    auto native = coro::default_executor();
    const auto erased = coro::any_executor::make(native);
    auto copy = erased;
    sb::require(native.worker_count() == workers && copy.worker_count() == workers);
    for ( u32 i = 0; i < count; ++i ) {
      roots[i] = dispatch(i, &visits);
      sb::require(roots[i].valid());
      auto *frame = &roots[i].handle().promise();
      if ( i % 2 )
        native.submit(frame);
      else
        copy.submit(frame);
    }
  }
  coro::stop_coroutine_runtime();
  sb::require(visits.get(micron::memory_order_relaxed) == count);
  for ( u32 i = 0; i < count; ++i ) {
    sb::require(roots[i].done());
    const u64 result = roots[i].result();
    sb::require((result >> 32) == i && static_cast<u32>(result) == (i ^ 0xbafed00du));
  }
}

}

int
main()
{
  sb::test_case("borrowed and erased executors drain caller owned roots across restarts");
  sb::require(coro::work_stealing_executor{}.worker_count() == 0);
  sb::require(coro::any_executor{}.worker_count() == 0);
  roundtrip(1);
  roundtrip(4);
  roundtrip(1);
  sb::end_test_case();
  return 1;
}
