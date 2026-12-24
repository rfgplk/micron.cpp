//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1
#include "../../src/thread/spawn.hpp"
#include "../snowball/snowball.hpp"

namespace mc = micron;

namespace
{
using flag = mc::atomic_token<bool>;

struct add_once {
  int *sum;

  explicit add_once(int &s) : sum(&s) { }

  add_once(const add_once &) = delete;
  add_once(add_once &&) = default;

  void
  operator()(int &x) &&
  {
    *sum += ++x;
  }
};

template<typename Worker>
void
drain()
{
  constexpr usize bytes = 512 * 1024;
  auto *stack = mc::addrmap(bytes);
  sb::require(!mc::mmap_failed(stack));
  auto attr = mc::__thread_attr_with_stack(mc::posix::getpid(), mc::posix::sched_other, stack, bytes);
  int sum = 0;
  flag ready{ false }, release{ false };
  Worker w(attr, [&] {
    ready.store(true);
    mc::until_timeout(5000.0, [&] { return release.get(); });
  });
  sb::require(mc::until_timeout(2000.0, [&] { return ready.get(); }));
  sb::require(w.is_working());
  int expected = 0;
  for ( int i = 0; i < 128; ++i ) {
    w[add_once(sum), i];
    expected += i + 1;
    (void)w.stats();
  }
  w.stop();
  w.stop();
#if defined(__cpp_exceptions)
  bool rejected = false;
  auto extra = [&] { ++sum; };
  try {
    w[extra];
  } catch ( const mc::except::thread_error & ) {
    rejected = true;
  }
  sb::require(rejected);
#endif
  release.store(true);
  sb::require(w.join() == 0 && !w.is_working() && sum == expected);
  w.stop();
  sb::require(!w.is_working() && w.join() == 0);
  *reinterpret_cast<volatile byte *>(stack) = 72;
  sb::require(mc::munmap(stack, bytes) == 0);
}

#if defined(__cpp_exceptions)
struct refused { };

struct refusing_capture {
  refusing_capture() = default;

  refusing_capture(refusing_capture &&) { throw refused{}; }

  void
  operator()() const
  {
  }
};
#endif

struct delayed_capture {
  flag &entered;
  flag &release;
  int &calls;

  delayed_capture(flag &e, flag &r, int &n) : entered(e), release(r), calls(n) { }

  delayed_capture(const delayed_capture &o) : delayed_capture(o.entered, o.release, o.calls)
  {
    entered.store(true);
    mc::until_timeout(5000.0, [&] { return release.get(); });
  }

  delayed_capture(delayed_capture &&) = default;

  void
  operator()()
  {
    ++calls;
  }
};

void
recursive()
{
  mc::concurrent_arena arena;
  auto &slot = arena.create();
  flag submitted{ false };
  u32 calls = 0;
  arena.add([&] {
    for ( usize i = 0; i < 300; ++i ) arena.add([&] { ++calls; });
    submitted.store(true);
  });
  sb::require(mc::until_timeout(5000.0, [&] { return submitted.get(); }));
  arena.await(slot);
  sb::require(calls == 300 && arena.join_all() == 0);
}

void
publishing()
{
  mc::concurrent_arena arena;
  auto &slot = arena.create();
  flag entered{ false }, release{ false };
  int calls = 0;
  delayed_capture job(entered, release, calls);
  mc::thread<> producer([&] { arena.add(job); });
  sb::require(mc::until_timeout(2000.0, [&] { return entered.get(); }));
  arena.stop_all();
  sb::require(slot.thread.try_join() == mc::error::busy);
  release.store(true);
  sb::require(producer.join() == 0 && arena.join_all() == 0 && calls == 1);
}

void
persistent()
{
  mc::concurrent_arena arena;
  sb::require(arena.count() == 0 && arena.list().size() == 0 && !arena.contains(pthread_t{}));
#if defined(__cpp_exceptions)
  bool rejected = false;
  try {
    arena.create(refusing_capture{});
  } catch ( const refused & ) {
    rejected = true;
  }
  sb::require(rejected && arena.count() == 0);
#endif
  flag release{ false }, entered{ false };
  auto &slot = arena.create([&] {
    entered.store(true);
    mc::until_timeout(5000.0, [&] { return release.get(); });
  });
  sb::require(mc::until_timeout(2000.0, [&] { return entered.get(); }));
  sb::require(arena.count() == 1 && arena.list().size() == 1 && arena.contains(slot));
  const auto id = slot.thread.native_handle();
  sb::require(id > 0 && arena.contains(id) && slot.name().size() > 0);
  (void)arena.stats(slot);
  (void)arena.stats(id);
  arena.lower_priority(slot, 0);
  arena.increase_priority(slot, 0);
  int seen = 0;
  arena.add([&] { seen = static_cast<int>(arena.count()); });
  release.store(true);
  sb::require(arena.join_all() == 0 && seen == 1);
  sb::require(!arena.contains(id) && !slot.thread.is_working());
}

void
standard()
{
  mc::standard_arena arena;
  mc::standard_arena::type outside;
  sb::require(!arena.contains(outside) && !arena.contains(pthread_t{}));
  flag release{ false };
  auto &slot = arena.create([&] {
    if ( !mc::until_timeout(5000.0, [&] { return release.get(); }) ) return false;
    return arena.count() > 0;
  });
  sb::require(arena.contains(slot) && !arena.contains(outside) && arena.list().size() == 1);
  auto id = slot.thread.thread_id();
  sb::require(id > 0 && arena.contains(id) && arena.join(id, 0) == mc::error::busy);
  (void)arena.stats(slot);
  arena.lower_priority(slot, 0);
  arena.increase_priority(slot, 0);
  if ( mc::which_cpu() < slot.cpu_mask.core_count() ) arena.move_thread(slot, static_cast<int>(mc::which_cpu()));
  release.store(true);
  arena.await(slot);
  sb::require(slot.thread.result<bool>() && arena.join_all(0) == 0 && arena.count() == 0);
  auto &top = arena.create_realtime_at(0, 3u, [] { });
  sb::require(top.attrs().sched_priority == 3 && top.attrs().sched_policy == mc::posix::sched_fifo);
  arena.clean();
  flag started{ false };
  arena.create([&] {
    started.store(true);
    mc::until_timeout(5000.0, [] {
      mc::micthread::cancel();
      return false;
    });
  });
  sb::require(mc::until_timeout(2000.0, [&] { return started.get(); }));
  arena.force_clean();
  sb::require(arena.count() == 0);
}

void
restart()
{
  constexpr usize jobs = 257;
  for ( int pass = 0; pass < 3; ++pass ) {
    mc::start_concurrent_pools();
    auto *pool = mc::__parallel_pool();
    sb::require(pool && pool->count() > 0 && pool->count() <= mc::concurrent_threads);
    const auto n = pool->count();
    mc::start_concurrent_pools();
    sb::require(mc::__parallel_pool() == pool && pool->count() == n);
    mc::atomic_token<u32> done{ 0 };
    for ( usize i = 0; i < jobs; ++i ) pool->add([&] { done.fetch_add(1, mc::memory_order_relaxed); });
    mc::end_concurrent_pools();
    sb::require(done.get() == jobs && pool->count() == 0);
    mc::end_concurrent_pools();
  }
}
}      // namespace

int
main()
{
#if defined(__micron_freestanding)
  sb::print("thread arena invariants, freestanding");
#else
  sb::print("thread arena invariants, hosted");
#endif
  sb::test_case("queue stop seals submissions and drains accepted tasks");
  drain<mc::void_thread<>>();
  drain<mc::async_thread<>>();
  sb::end_test_case();

  sb::test_case("arena membership and shutdown cover live slots only");
  persistent();
  publishing();
  recursive();
  standard();
  sb::end_test_case();

  sb::test_case("explicit pool shutdown drains work and supports restart");
  restart();
  sb::end_test_case();
  return 1;
}
