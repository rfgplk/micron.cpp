//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/tasks/tasks.hpp"
#if defined(__micron_eh)
#include "../../src/sync/latch.hpp"
#include "../../src/thread/thread_types/auto_thread.hpp"
#endif
#include "../snowball/snowball.hpp"

namespace coro = micron::coro;
using micron::task;

namespace
{

task<void>
empty()
{
  co_return;
}

struct alignas(256) counted {
  int *live;

  explicit counted(int *n) : live(n) { ++*live; }
  counted(counted &&other) noexcept : live(other.live) { ++*live; }
  ~counted() { --*live; }

  task<int>
  operator()()
  {
    co_return reinterpret_cast<usize>(this) % alignof(counted) == 0 ? *live : -1;
  }
};

void
owned_callable()
{
  int live = 0;
  int result = 0;
  auto parent = empty();
  auto child = coro::fork(&result, counted(&live))().await_suspend(parent.handle());
  sb::require(child && live == 1);
  child.resume();
  sb::require(parent.done() && result == 1 && live == 1);
  coro::__join_resume(&parent.handle().promise());
  sb::require(live == 0);
}

void
join_orders()
{
  auto owner = empty();
  auto *parent = &owner.handle().promise();
  parent->__pushed_kind = coro::__frame_base::__kind_fork;
  coro::__frame_base child;
  child.__parent = parent;
  const std::coroutine_handle<> noop = std::noop_coroutine();

  sb::require(coro::__child_complete(&child) == noop);
  coro::__count_take(parent);
  sb::require(coro::__join_suspend(parent) == parent->__self);
  coro::__join_resume(parent);

  constexpr u32 n = 65537;
  for ( u32 i = 0; i < n; ++i ) coro::__count_take(parent);
  sb::require(coro::__join_suspend(parent) == noop);
  for ( u32 i = 1; i < n; ++i ) sb::require(coro::__child_complete(&child) == noop);
  sb::require(coro::__child_complete(&child) == parent->__self);
  coro::__join_resume(parent);

  for ( u32 i = 0; i < n; ++i ) {
    coro::__count_take(parent);
    sb::require(coro::__child_complete(&child) == noop);
  }
  sb::require(coro::__join_suspend(parent) == parent->__self);
  coro::__join_resume(parent);
}

#if defined(__micron_eh) && !defined(__micron_eh_single_threaded)
[[noreturn, gnu::noinline]] void
throw_value(int value)
{
  throw value;
}

void
first_throws()
{
  micron::latch start(4);
  int caught[4]{};
  auto worker = [&](int i) {
    start.count_down();
    start.wait();
    try {
      throw_value(i + 1);
    } catch ( int value ) {
      caught[i] = value;
    }
  };
  {
    micron::auto_thread<> first(worker, 0);
    micron::auto_thread<> second(worker, 1);
    micron::auto_thread<> third(worker, 2);
    worker(3);
  }
  for ( int i = 0; i < 4; ++i ) sb::require(caught[i] == i + 1);
}
#endif

#if !defined(__micron_freestanding) || defined(__micron_eh)
task<int>
missing()
{
  return {};
}

task<int>
valid()
{
  co_return 47;
}

task<int>
failure()
{
  co_await coro::reschedule();
  throw 1;
}

task<bool>
failures()
{
  coro::eventual<int> errors[64];
  for ( auto &e : errors ) co_await coro::fork(e, failure);
  bool raised = false;
  try {
    co_await coro::join;
  } catch ( ... ) {
    raised = true;
  }
  for ( auto &e : errors )
    if ( !e.__failed() ) co_return false;
  coro::eventual<int> absent;
  co_await coro::fork(absent, missing);
  try {
    co_await coro::join;
    co_return false;
  } catch ( ... ) {
  }
  int result = 0;
  co_await coro::fork(&result, valid)();
  co_await coro::join;
  co_return raised &&absent.__failed() && result == 47;
}
#endif

}

int
main()
{
#if defined(__micron_eh) && !defined(__micron_eh_single_threaded)
  sb::test_case("simultaneous first throws find their handlers on every thread");
  first_throws();
  sb::end_test_case();
#endif

  sb::test_case("fork retains one aligned callable until join");
  owned_callable();
  sb::end_test_case();

  sb::test_case("completion before take and wide joins in both completion orders");
  join_orders();
  sb::end_test_case();

#if !defined(__micron_freestanding) || defined(__micron_eh)
  sb::test_case("each failed child reports its error and the next join starts clean");
  coro::start_coroutine_runtime(4);
  sb::require(coro::sync_wait(failures()));
  coro::stop_coroutine_runtime();
  sb::end_test_case();
#endif
  return 1;
}
