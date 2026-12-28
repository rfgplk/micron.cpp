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

static_assert(coro::__impl::__matches_slot<int, int>);
static_assert(coro::__impl::__matches_slot<coro::eventual<int>, int>);
static_assert(!coro::__impl::__matches_slot<i32, i64>);
static_assert(!coro::__impl::__matches_slot<coro::eventual<i32>, i64>);

struct alignas(128) value {
  int n;
};

task<value>
aligned_result(int n)
{
  co_return value{ n };
}

micron::generator<value>
aligned_sequence()
{
  co_yield value{ 19 };
}

micron::generator<int &>
references(int *p)
{
  co_yield *p;
}

struct alignas(256) payload {
  int n;
};

[[gnu::noinline]] usize
observed_address(const void *p)
{
  volatile usize address = reinterpret_cast<usize>(p);
  return address;
}

[[gnu::noinline]] task<usize>
parameter(payload v)
{
  co_await std::suspend_always();
  co_return observed_address(&v);
}

[[gnu::noinline]] task<void>
local(usize *addresses)
{
  payload v{};
  addresses[0] = observed_address(&v);
  co_await std::suspend_always();
  addresses[1] = observed_address(&v);
}

[[gnu::noinline]] micron::generator<usize>
generate(payload v)
{
  co_yield observed_address(&v);
}

void
frame_alignment()
{
  auto parameter_task = parameter(payload{});
  if ( !parameter_task.valid() ) sb::error("aligned parameter task allocation failed");
  parameter_task.handle().resume();
  parameter_task.handle().resume();
  sb::require(parameter_task.done() && parameter_task.result() % alignof(payload) == 0);

  usize addresses[2]{};
  auto local_task = local(addresses);
  if ( !local_task.valid() ) sb::error("aligned local task allocation failed");
  local_task.handle().resume();
  local_task.handle().resume();
  sb::require(local_task.done() && addresses[0] == addresses[1]);
  sb::require(addresses[0] && addresses[0] % alignof(payload) == 0);

  auto sequence = generate(payload{});
  auto it = sequence.begin();
  sb::require(it != sequence.end() && *it % alignof(payload) == 0);
}

void
alignment_and_iteration()
{
  auto result = aligned_result(7);
  if ( !result.valid() ) sb::error("aligned result task allocation failed");
  sb::require(reinterpret_cast<usize>(result.handle().address()) % alignof(value) == 0);
  result.handle().resume();
  sb::require(result.done() && result.result().n == 7);

  auto sequence = aligned_sequence();
  auto it = sequence.begin();
  sb::require(it != sequence.end() && it->n == 19);
  sb::require(reinterpret_cast<usize>(it.operator->()) % alignof(value) == 0);
  ++it;
  sb::require(it == sequence.end());
  sb::require(sequence.begin() == sequence.end());

  int n = 1;
  auto gen = references(&n);
  auto ref = gen.begin();
  sb::require(ref.operator->() == &n);
  *ref = 21;
  sb::require(n == 21);
  ++ref;
  sb::require(gen.begin() == gen.end());
}

struct tracked {
  int *live;

  explicit tracked(int *p) : live(p) { ++*live; }

  tracked(const tracked &o) : live(o.live) { ++*live; }

  tracked(tracked &&o) noexcept : live(o.live) { ++*live; }

  ~tracked() { --*live; }
};

task<tracked>
construct(int *live)
{
  co_return live;
}

task<int>
number()
{
  co_return 42;
}

task<bool>
bindings()
{
  int n = 0;
  auto done = number();
  if ( !done.valid() ) sb::error("number task allocation failed");
  done.handle().resume();
  co_await coro::fork_task(&n, micron::move(done));
  co_await coro::join;
  if ( n != 42 || done.valid() ) co_return false;
  int live = 0;
  {
    coro::eventual<tracked> result;
    co_await coro::call(&result, construct)(&live);
    if ( live != 1 ) co_return false;
    co_await coro::call(&result, construct)(&live);
    if ( live != 1 ) co_return false;
  }
  co_return live == 0;
}

task<bool>
captured()
{
  constexpr int count = 32;
  int live = 0;
  int out[count]{};
  coro::manual_reset_event go;
  for ( int i = 0; i < count; ++i ) {
    auto fn = [i, &go, owner = tracked(&live)]() -> task<int> {
      co_await go;
      co_return *owner.live == 0 ? -1 : i + 1;
    };
    co_await coro::fork(&out[i], micron::move(fn))();
  }
  bool ok = live >= count;
  go.set();
  co_await coro::join;
  for ( int i = 0; i < count; ++i ) ok &= out[i] == i + 1;
  co_return ok &&live == 0;
}

#if !defined(__micron_freestanding) || defined(__micron_eh)
task<int>
fail()
{
  throw 1;
  co_return 9;
}

task<void>
fail_void()
{
  throw 1;
  co_return;
}

[[noreturn]] task<int>
bad_maker()
{
  throw 1;
}

struct throwing_assignment {
  throwing_assignment() = default;
  throwing_assignment(throwing_assignment &&) noexcept = default;

  [[noreturn]] throwing_assignment &
  operator=(throwing_assignment &&)
  {
    throw 1;
  }
};

task<throwing_assignment>
assign()
{
  co_return throwing_assignment{};
}

struct partial_spawn {
  int *copies;
  bool *finished;

  partial_spawn(int *c, bool *f) : copies(c), finished(f) { }

  partial_spawn(partial_spawn &&) = default;

  partial_spawn(const partial_spawn &o) : copies(o.copies), finished(o.finished)
  {
    if ( ++*copies == 2 ) throw 1;
  }

  task<int>
  operator()(usize)
  {
    co_await coro::reschedule_fair();
    *finished = true;
    co_return 5;
  }
};

task<bool>
call_errors()
{
  int caught = 0;
  coro::eventual<int> result;
  coro::eventual<void> state;
  try {
    co_await coro::call(&result, fail)();
  } catch ( ... ) {
    ++caught;
  }
  if ( !result.__failed() ) co_return false;
  co_await coro::call(&result, number)();
  if ( result.__failed() || result.get() != 42 ) co_return false;
  try {
    co_await coro::call(&state, fail_void)();
  } catch ( ... ) {
    ++caught;
  }
  try {
    co_await coro::call(coro::discard, bad_maker)();
  } catch ( ... ) {
    ++caught;
  }
  try {
    co_await coro::call(static_cast<int *>(nullptr), number)();
  } catch ( ... ) {
    ++caught;
  }
  throwing_assignment dst;
  try {
    co_await coro::call(&dst, assign)();
  } catch ( ... ) {
    ++caught;
  }
  int copies = 0;
  bool finished = false;
  try {
    (void)co_await coro::spawn_many(3, partial_spawn(&copies, &finished));
  } catch ( ... ) {
    ++caught;
  }
  co_return caught == 6 && state.__failed() && finished;
}
#endif

}

int
main()
{
  sb::test_case("overaligned results and exhausted generators");
  alignment_and_iteration();
  frame_alignment();
  sb::end_test_case();

  coro::start_coroutine_runtime(1);
  sb::test_case("completed tasks and sequential result bindings");
  sb::require(coro::sync_wait(bindings()));
  sb::end_test_case();

  sb::test_case("suspended children retain their individual closure objects until join");
  sb::require(coro::sync_wait(captured()));
  sb::end_test_case();

#if !defined(__micron_freestanding) || defined(__micron_eh)
  sb::test_case("bound serial calls report construction execution and assignment failures");
  sb::require(coro::sync_wait(call_errors()));
  sb::end_test_case();
#endif
  coro::stop_coroutine_runtime();
  return 1;
}
