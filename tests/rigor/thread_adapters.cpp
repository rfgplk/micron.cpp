//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1
#include "../../src/thread/callbacks.hpp"
#include "../../src/thread/coroutine/executor.hpp"
#include "../../src/thread/status_thread.hpp"
#include "../snowball/snowball.hpp"

namespace mc = micron;

namespace
{
struct executor {
  int *calls;

  const executor *operator&() const = delete;

  void
  submit(mc::coro::__frame_base *) const
  {
    ++*calls;
  }

  usize
  worker_count() const
  {
    return 17;
  }
};

static_assert(mc::coro::executor<const executor>);

int visits;

void
count()
{
  ++visits;
}

void
nested()
{
  visits += 7;
  mc::add_callback(count);
}

void
on_child(int)
{
}

struct status {
  mc::status_thread<> owner;
  mc::atomic_token<bool> published{ false };
  bool passed = false;
};

void
status_callback(void *p)
{
  auto &s = *static_cast<status *>(p);
  if ( !mc::until_timeout(2000.0, [&] { return s.published.get(); }) ) return;
  s.passed = s.owner.try_join() == -mc::error::deadlock && s.owner.join() == -mc::error::deadlock;
}
}      // namespace

int
main()
{
#if defined(__micron_freestanding)
  sb::print("thread adapters, freestanding");
#else
  sb::print("thread adapters, hosted");
#endif
  sb::test_case("erased executor accepts a const target with a convertible worker count");
  int calls = 0;
  const executor e{ &calls };
  auto erased = mc::coro::any_executor::make(e);
  sb::require(erased.worker_count() == 17);
  erased.submit(nullptr);
  sb::require(calls == 1 && mc::coro::any_executor{}.worker_count() == 0);
  sb::end_test_case();

  sb::test_case("callbacks may register their successors without holding the registry lock");
  mc::add_callback(nested);
  sb::require(mc::__default_callback(nullptr) == 0 && visits == 7);
  sb::require(mc::__default_callback(nullptr) == 0 && visits == 8);
  sb::require(mc::__default_callback(nullptr) == -1);
  sb::end_test_case();

  sb::test_case("thread launch preserves an application child-process handler");
  const auto saved = mc::query_handler(mc::signal::child);
  mc::create_handler(on_child, mc::signal::child);
  mc::thread<> worker([] { });
  sb::require(worker.join() == 0);
  const auto after = mc::query_handler(mc::signal::child);
  mc::posix::sigaction(static_cast<int>(mc::signal::child), saved, nullptr);
  sb::require(after.sigaction_handler.sa_handler == on_child);
  sb::end_test_case();

  sb::test_case("status callback cannot consume its own kernel join token");
  status s;
  sb::require(s.owner.start(nullptr, nullptr) == -mc::error::invalid_arg);
#if defined(__micron_freestanding)
  sb::require(s.owner.start(status_callback, &s) == 0);
  s.published.store(true);
  sb::require(s.owner.join() == 0 && s.passed && s.owner.mapped_bytes() == 0);
#else
  sb::require(s.owner.start(status_callback, &s) == -mc::error::op_not_supported);
  sb::require(!s.owner.id() && !s.owner.mapped_bytes() && s.owner.join() == 0);
#endif
  sb::end_test_case();

  sb::test_case("invalid CPU numbers leave affinity untouched and never index cache storage");
  mc::cpu_t<true> cpu;
  const auto initial = cpu.get();
  sb::require(cpu.pin(mc::posix::cpu_setsize) == ~0u && cpu.get().cpu_equal(initial));
  sb::require(mc::park_cpu(mc::posix::cpu_setsize) == ~0u);
  mc::proc_t local;
  sb::require(local.core(~0u).freq == 0 && !local.is_probed_full());
  sb::require(!local.l1d(256) && !local.l1i(256) && !local.l2(~0u) && !local.l3(~0u));
  sb::require(local.cache_line_size(~0u) == 64);
  mc::scheduler_t policy(0);
  policy.set_scheduler(mc::schedulers::fifo);
  sb::require(policy.is_realtime() && policy.get_priority() == 99);
  policy.set_scheduler(mc::schedulers::deadline);
  policy.enable_deadline(16384);
  sb::require(policy.is_deadline());
  policy.set_scheduler(mc::schedulers::normal);
  sb::require(policy.is_scheduled() && policy.get_priority() == 0);
  sb::end_test_case();
  return 1;
}
