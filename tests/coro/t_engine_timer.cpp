//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_CORO_TIMER_DRAIN_GRACE_NS 50000000ull
#define MICRON_CORO_IO_DRAIN_GRACE_NS 50000000ull

#include "../../src/tasks/coroutine/cl_sched.hpp"
#include "../snowball/snowball.hpp"

namespace coro = micron::coro;
static micron::atomic_token<u32> wakes{ 0 }, drops{ 0 };

struct watch {
  ~watch() { drops.fetch_add(1, micron::memory_order_relaxed); }
};

static micron::task<void>
sleeper()
{
  watch guard;
  co_await coro::sleep_for_ms(600000);
  wakes.fetch_add(1, micron::memory_order_relaxed);
}

static micron::task<void>
nested_sleep()
{
  auto deadline = coro::sleep_for_ms(125).__deadline;
  co_await coro::sleep_until(deadline);
  micron::timespec_t now{};
  micron::clock_gettime(micron::clock_monotonic, now);
  if ( coro::__ts_le(deadline, now) ) wakes.fetch_add(1, micron::memory_order_relaxed);
}

static micron::task<void>
blocking_worker()
{
  coro::sync_wait(nested_sleep());
  co_return;
}

int
main()
{
  static int errors = 0;
  sb::check_callback([] { ++errors; });
  sb::test_case("saturated milliseconds cannot turn into a short interval");
  {
    auto huge = coro::sleep_for_ms((~u64{ 0 } / 1000000ull) + 1);
    auto small = coro::sleep_for_ms(60000);
    sb::check(coro::__ts_le(small.__deadline, huge.__deadline));
    micron::timespec_t t{ micron::numeric_limits<decltype(huge.__deadline.tv_sec)>::max(), 999999999 };
    const auto limit = t;
    coro::__ts_add_ns(t, 1);
    sb::check(t.tv_sec == limit.tv_sec && t.tv_nsec == limit.tv_nsec);
  }
  sb::end_test_case();

  sb::test_case("manually parked timers unregister on destruction");
  coro::start_coroutine_runtime(2);
  {
    auto root = sleeper();
    root.handle().resume();
    sb::check(!root.done());
  }
  sb::check(coro::__global_engine->pending_timers.get() == 0);
  sb::check(drops.get() == 1 && wakes.get() == 0);
  sb::end_test_case();

  sb::test_case("grace cutoff releases detached roots and breaks scheduled promises");
  for ( int i = 0; i < 32; ++i ) coro::detach(sleeper());
  auto future = coro::schedule(sleeper());
  coro::stop_coroutine_runtime();
  sb::check(wakes.get() == 0 && drops.get() == 34);
  sb::check(future.__shared()->is_ready());
#if defined(__micron_exceptions)
  if ( future.__shared()->is_ready() ) {
    bool raised = false;
    try {
      future.get();
    } catch ( ... ) {
      raised = true;
    }
    sb::check(raised);
  }
#endif
  sb::end_test_case();

  sb::test_case("shutdown preserves the timeout of a worker in a nested wait");
  coro::start_coroutine_runtime(1);
  coro::detach(blocking_worker());
  coro::stop_coroutine_runtime();
  sb::check(wakes.get() == 1);
  sb::end_test_case();
  sb::require(errors == 0);
  return 1;
}
