//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/tasks/tasks.hpp"
#include "../snowball/snowball.hpp"

namespace coro = micron::coro;
using micron::task;

namespace
{

task<void>
wait_latch(coro::async_latch *latch)
{
  co_await *latch;
}

void
latch_counts()
{
  coro::async_latch latch(2);
  auto t = wait_latch(&latch);
  t.handle().resume();
  latch.count_down(0);
  latch.count_down(-1);
  latch.count_down();
  sb::require(!t.done() && !latch.try_wait());
  latch.count_down(0x7fffffffffffffffLL);
  sb::require(t.done() && latch.try_wait());
  latch.count_down(0x7fffffffffffffffLL);
  latch.count_down(-1);
  sb::require(latch.try_wait());

  coro::async_latch open(-1);
  sb::require(open.try_wait());
  coro::async_barrier zero(0);
  sb::require(zero.arrive_and_wait().await_ready());
}

template<bool Shared>
task<void>
twice(coro::async_rwlock *rw, coro::manual_reset_event *go)
{
  auto wait = [rw]() {
    if constexpr ( Shared )
      return rw->lock_shared();
    else
      return rw->lock();
  }();
  for ( int i = 0; i < 2; ++i ) {
    if ( i ) co_await *go;
    co_await wait;
    if constexpr ( Shared )
      rw->unlock_shared();
    else
      rw->unlock();
  }
}

template<bool Shared>
void
reuse()
{
  coro::async_rwlock rw;
  coro::manual_reset_event go;
  sb::require(rw.lock().await_ready());
  auto t = twice<Shared>(&rw, &go);
  t.handle().resume();
  sb::require(!t.done());
  rw.unlock();
  sb::require(!t.done() && rw.lock().await_ready());
  go.set();
  sb::require(!t.done());
  rw.unlock();
  sb::require(t.done());
}

const micron::atomic_token<u32> *last_cancel;

void
cancel_hook(const micron::atomic_token<u32> *flag) noexcept
{
  last_cancel = flag;
}

void
cancellation()
{
  auto prev = __atomic_exchange_n(&coro::__io_cancel_hook, &cancel_hook, __ATOMIC_ACQ_REL);
  coro::cancellation_source source;
  source.cancel();
  sb::require(last_cancel == source.token().__raw() && source.token().cancelled());
  coro::fork_group group;
  group.request_cancel();
  sb::require(last_cancel == group.token().__raw() && group.token().cancelled());
  __atomic_store_n(&coro::__io_cancel_hook, prev, __ATOMIC_RELEASE);
}

struct alignas(128) member {
  int *live;

  explicit member(int *n) : live(n) { ++*live; }

  member(member &&o) noexcept : live(o.live) { ++*live; }

  ~member() { --*live; }

  task<void>
  operator()(bool *ok)
  {
    co_await coro::reschedule_fair();
    *ok = reinterpret_cast<usize>(this) % alignof(member) == 0;
  }
};

task<bool>
group_lifetime()
{
  int live = 0;
  bool aligned = false;
  coro::fork_group group;
  group.spawn(member(&live), &aligned);
  co_await group.join();
  co_return live == 0 && aligned &&group.outstanding() == 0;
}

task<bool>
cancelled_child()
{
  co_return co_await coro::cancelpoint();
}

task<bool>
bound_fork()
{
  bool cancelled = false;
  coro::cancellation_source source;
  auto child = cancelled_child();
  source.bind(child);
  source.cancel();
  co_await coro::fork_task(&cancelled, micron::move(child));
  co_await coro::join;
  co_return cancelled;
}

#if defined(__micron_exceptions)
task<void>
failed_member(coro::manual_reset_event *go)
{
  co_await *go;
  throw 1;
}

task<bool>
expect_failure(coro::fork_group *group)
{
  try {
    co_await group->join();
  } catch ( ... ) {
    co_return true;
  }
  co_return false;
}

task<bool>
group_errors()
{
  coro::fork_group group;
  coro::manual_reset_event go;
  group.spawn(failed_member, &go);
  bool a = false, b = false;
  co_await coro::fork(&a, expect_failure)(&group);
  co_await coro::fork(&b, expect_failure)(&group);
  go.set();
  co_await coro::join;
  if ( !a || !b || group.outstanding() ) co_return false;

  group.spawn(failed_member, &go);
  while ( group.outstanding() ) co_await coro::reschedule_fair();
  if ( !(co_await expect_failure(&group)) ) co_return false;
  group.spawn(cancelled_child);
  co_await group.join();
  co_return group.outstanding() == 0;
}
#endif

}

int
main()
{
  sb::test_case("saturating latch countdown and zero barrier");
  latch_counts();
  sb::end_test_case();

  sb::test_case("grant state is cleared when reusing reader and writer awaiters");
  reuse<true>();
  reuse<false>();
  sb::end_test_case();

  sb::test_case("source and group cancellation publish their own flags");
  cancellation();
  sb::end_test_case();

  coro::start_coroutine_runtime(1);
  sb::test_case("group join follows destruction of aligned callables");
  sb::require(coro::sync_wait(group_lifetime()));
  sb::require(coro::sync_wait(bound_fork()));
  sb::end_test_case();

#if defined(__micron_exceptions)
  sb::test_case("all parked group joiners see failure and successful reuse clears it");
  sb::require(coro::sync_wait(group_errors()));
  sb::end_test_case();
#endif
  coro::stop_coroutine_runtime();
  return 1;
}
