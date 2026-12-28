//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/tasks/tasks.hpp"
#include "../snowball/snowball.hpp"

namespace coro = micron::coro;
using micron::chan_status;
using micron::task;

namespace
{

task<void>
empty()
{
  co_return;
}

task<bool>
take(coro::async_semaphore *s)
{
  co_return co_await s->acquire();
}

void
semaphore_handoff()
{
  auto holder = empty();
  coro::async_semaphore sem;
  auto pending = sem.acquire();
  sb::require(!pending.await_ready());
  sem.release(3);
  sb::require(!pending.await_suspend(holder.handle()));
  sb::require(pending.await_resume());
  sb::require(sem.try_acquire_many(9) == 2);
  sb::require(!sem.try_acquire());

  auto interrupted = sem.acquire();
  sb::require(!interrupted.await_ready());
  sem.abort();
  sb::require(!interrupted.await_suspend(holder.handle()));
  sb::require(!interrupted.await_resume());
  sem.release();
  sb::require(!sem.try_acquire());
  sb::require(!sem.try_acquire_many(3));

  coro::async_semaphore debt(-3);
  auto a = take(&debt);
  auto b = take(&debt);
  a.handle().resume();
  b.handle().resume();
  debt.release(3);
  sb::require(!a.done() && !b.done());
  debt.release();
  sb::require(!a.done() && b.done() && b.result());
  debt.abort();
  sb::require(a.done() && !a.result());
  debt.abort();

  coro::async_semaphore large;
  constexpr i64 max = 0x7fffffffffffffffLL;
  large.release(max);
  large.release(7);
  sb::require(large.try_acquire_many(max) == max);
  sb::require(!large.try_acquire());
}

void
concurrent_credits()
{
  constexpr i64 n = 8192;
  coro::async_semaphore sem(-3);
  micron::auto_thread<> first([&]() {
    for ( i64 i = 0; i < n; ++i ) sem.release(2);
  });
  micron::auto_thread<> second([&]() {
    for ( i64 i = 0; i < n; ++i ) sem.release(3);
  });
  i64 acquired = 0;
  for ( i64 i = 0; i < n; ++i ) acquired += sem.try_acquire_many(7);
  first.join();
  second.join();
  acquired += sem.try_acquire_many(5 * n);
  sb::require(acquired == 5 * n - 3 && !sem.try_acquire());
}

template<class Channel>
task<bool>
reservation(Channel *ch)
{
  micron::chan_pull<int> item{};
  co_await coro::fork(&item, [ch]() { return ch->pull(); })();
  if constexpr ( requires { ch->post(5); } )
    ch->post(5);
  else
    ch->push(5);
  ch->close();
  ch->close();
  int late = -1;
  const auto status = ch->try_pull(late);
  co_await coro::join;
  co_return item.ok &&item.value == 5 && late == -1 && status == chan_status::closed;
}

task<bool>
bulk()
{
  micron::async_channel<int, 3> ch;
  int src[6]{ 2, 4, 6, 8, 10, 12 };
  int dst[6]{};
  usize count = 0;
  co_await coro::fork(&count, [&ch, &src]() { return ch.push_bulk(src, 6); })();
  ch.close();
  co_await coro::join;
  const usize n = co_await ch.pull_bulk(dst, 6);
  const auto tail = co_await ch.pull();
  const bool pushed = co_await ch.push(9);
  co_return n == 3 && count == 3 && dst[0] == 2 && dst[1] == 4 && dst[2] == 6 && dst[3] == 0 && !tail.ok && !pushed && !ch.post(1);
}

struct marker {
  void (*notify)() = nullptr;
  int value = 0;

  marker() = default;

  marker(void (*f)(), int v) : notify(f), value(v) { }

  marker(marker &&o) noexcept : value(o.value)
  {
    if ( o.notify ) o.notify();
  }

  marker &operator=(marker &&) = default;
};

micron::async_channel<marker, 1> bounded;
micron::unbounded_channel<marker> dynamic;
micron::sync_channel<marker, 1> sync;
chan_status during_publication = chan_status::ok;

void
close_on_publish()
{
  marker out;
  sb::require(bounded.post(marker(
      []() {
        bounded.close();
        marker check;
        during_publication = bounded.try_pull(check);
      },
      23)));
  sb::require(during_publication == chan_status::empty);
  sb::require(bounded.try_pull(out) == chan_status::ok && out.value == 23);
  sb::require(bounded.try_pull(out) == chan_status::closed);

  sb::require(!dynamic.push(marker([]() { dynamic.close(); }, 19)));
  sb::require(dynamic.try_pull(out) == chan_status::closed);

  sb::require(sync.try_push(marker([]() { sync.close(); }, 17)));
  sb::require(!sync.try_push(marker{}));
  sb::require(sync.pull(out) && out.value == 17);
  sb::require(!sync.try_pull(out) && !sync.pull(out));
}

void
native_waits()
{
  micron::sync_channel<int, 1> ch;
  constexpr int n = 2048;
  micron::auto_thread<> writer([&]() {
    for ( int i = 0; i < n; ++i ) ch.push(i);
    ch.close();
  });
  int value = -1;
  for ( int i = 0; i < n; ++i ) sb::require(ch.pull(value) && value == i);
  sb::require(!ch.pull(value));
  writer.join();

  micron::sync_channel<int, 1> full;
  sb::require(full.push(7));
  bool accepted = true;
  micron::auto_thread<> blocked([&]() { accepted = full.push(8); });
  full.close();
  blocked.join();
  sb::require(!accepted && full.pull(value) && value == 7 && !full.pull(value));
}

}

int
main()
{
  sb::test_case("release and abort between ready and waiter registration");
  semaphore_handoff();
  sb::end_test_case();

  sb::test_case("concurrent semaphore releases preserve each permit");
  concurrent_credits();
  sb::end_test_case();

  sb::test_case("close from an element constructor cannot precede a later publication");
  close_on_publish();
  sb::end_test_case();

  sb::test_case("native channels preserve fifo under backpressure and wake on close");
  native_waits();
  sb::end_test_case();

  coro::start_coroutine_runtime(1);
  sb::test_case("a closed channel leaves each assigned permit with its reader");
  micron::async_channel<int, 1> a;
  micron::unbounded_channel<int> b;
  sb::require(coro::sync_wait(reservation(&a)));
  sb::require(coro::sync_wait(reservation(&b)));
  sb::end_test_case();

  sb::test_case("close wakes blocked bulk writers and preserves the buffered prefix");
  sb::require(coro::sync_wait(bulk()));
  sb::end_test_case();
  coro::stop_coroutine_runtime();

  return 1;
}
