//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1

#include "../../src/std.hpp"
#include "../../src/sync/async.hpp"
#include "../../src/sync/channel.hpp"
#include "../../src/sync/contract.hpp"
#include "../../src/sync/defer.hpp"
#include "../../src/sync/expect.hpp"
#include "../../src/sync/inlet.hpp"
#include "../../src/sync/latch.hpp"
#include "../../src/sync/semaphore.hpp"
#include "../../src/sync/until.hpp"
#include "../../src/sync/when.hpp"
#include "../../src/thread/thread_types/auto_thread.hpp"

#include "../snowball/snowball.hpp"

namespace
{
using namespace micron;
using sb::require;

template<typename Predicate>
void
eventually(Predicate ready)
{
  require(until_timeout(10000.0, [&] {
    if ( ready() ) return true;
    micron::yield();
    return false;
  }));
}

struct item {
  static inline int live = 0, repeated_moves = 0;
  [[maybe_unused]] static inline bool fail = false;
  int n = 0;

  static void
  check()
  {
#if defined(__micron_exceptions)
    if ( fail ) throw 7;
#endif
  }

  explicit item(int v = 0) : n(v) { ++live; }

  item(const item &o) : n(o.n)
  {
    check();
    ++live;
  }

  item(item &&o) : n(o.n)
  {
    check();
    if ( o.n < 0 ) ++repeated_moves;
    o.n = -1;
    ++live;
  }

  item &
  operator=(const item &o)
  {
    check();
    n = o.n;
    return *this;
  }

  item &
  operator=(item &&o)
  {
    check();
    n = o.n;
    o.n = -1;
    return *this;
  }

  ~item() { --live; }
};

void
channel_ownership()
{
  channel<item> c;
  item value(31), out;
#if defined(__micron_exceptions)
  item::fail = true;
  sb::require_throw([&] { c >> value; });
  require(!c && item::live == 2);
  sb::require_throw([&] { c >> micron::move(value); });
  require(!c && item::live == 2);
  item::fail = false;
#endif
  c >> value >> item(37);
  c << out;
  require(out.n == 37);
  c << out;
  require(out.n == 31 && !c && item::repeated_moves == 0);
}

#if defined(__micron_exceptions)
template<class Cell>
void
cell_unwind()
{
  Cell cell;
  item v(15);
  item::fail = true;
  sb::require_throw([&] { cell.store(v); });
  require(!cell.locked());
  sb::require_throw([&] { cell.store(micron::move(v)); });
  require(!cell.locked());
  sb::require_throw([&] { cell.reset(); });
  require(!cell.locked());
  sb::require_throw([&] { (void)cell.load(); });
  require(!cell.locked());
  sb::require_throw([&] { cell.apply([](item &) { throw 8; }); });
  require(!cell.locked());
  item::fail = false;
  cell.store(v);
  require(cell.load().n == 15);
}

struct action {
  int *calls;
  bool *fail;

  action(int *c, bool *f) : calls(c), fail(f) { }

  action(action &&other) : calls(other.calls), fail(other.fail)
  {
    if ( *fail ) throw 9;
  }

  void
  operator()() const noexcept
  {
    ++*calls;
  }
};
#endif

void
contract_lifetime()
{
  using rule = contract<contract_state::lenient, bool>;
  atomic_token<bool> entered(false), release(false), finished(false);
  rule original([&] {
    entered.store(true, memory_order::release);
    while ( !release.get(memory_order::acquire) ) micron::yield();
    finished.store(true, memory_order::release);
    return false;
  });
  original.sign();
  eventually([&] { return entered.get(); });
#if defined(__micron_exceptions)
  requirement_t<bool> extra(true);
  sb::require_throw([&] { original.require(extra); });
  sb::require_throw([&] { original.duration(1); });
  sb::require_throw([&] { original.enforce([] { return false; }); });
#endif
  original.satisfy();
  auto_thread<> unblock([&] {
    sleep_for(5);
    release.store(true, memory_order::release);
  });
  rule moved(micron::move(original));
  require(finished.get());
  moved.wait();
  require(!moved.violated());
  moved.sign();
  moved.wait();
  require(moved.violated());
}

void
contract_result()
{
  int callbacks = 0;
  int checks = 0;
  {
    contract<contract_state::enforcing, bool> rule([&] { return ++checks > 1; });
    rule.sign([&] {
      ++callbacks;
      return false;
    });
    rule.wait();
    rule.wait();
    require(rule.violated() && callbacks == 1);
    rule.sign();
    rule.wait();
    require(!rule.violated());
  }
  require(callbacks == 1 && checks == 2);
  {
    atomic_token<bool> started(false);
    contract<contract_state::lenient, bool> cancelled([&] {
      started.store(true);
      return false;
    });
    cancelled.duration(30000);
    cancelled.sign();
    eventually([&] { return started.get(); });
    __global_threadpool->force_clean();
    require(cancelled.violated());
    cancelled.wait();
  }
#if defined(__micron_exceptions)
  contract<contract_state::strict, bool> failed([]() -> bool { throw 3; });
  failed.sign();
  sb::require_throw([&] { failed.wait(); });
  require(failed.violated());
#endif
}

struct task {
  int *result;

  explicit task(int &v) : result(&v) { }

  task(const task &) = delete;

  task(task &&o) noexcept : result(o.result) { o.result = nullptr; }

  void
  operator()() && noexcept
  {
    *result = 41;
  }
};

void
async_ownership()
{
  int first = 0, second = 0, third = 0;
  int original = 7;
  start_concurrent_pools();
  (void)micron::async(task(first));
  (void)micron::async([&](int &local) { second = ++local; }, original);
  (void)micron::async([&](int &&local) { third = local; }, 13);
  end_concurrent_pools();
  require(first == 41 && original == 7 && second == 8 && third == 13);

  atomic_token<bool> flag(false), done(false);
  first = 0;
  micron::when(
      &flag,
      [&](task &&t) {
        micron::move(t)();
        done.store(true, memory_order::release);
      },
      task(first));
  flag.store(true, memory_order::release);
  eventually([&] { return done.get(memory_order::acquire); });
  __global_threadpool->clean();
  require(first == 41);
#if defined(__micron_exceptions)
  sb::require_throw([] { micron::when(nullptr, [] { }); });
  sb::require_throw([&] { micron::when_any([] { }, &flag, static_cast<atomic_token<bool> *>(nullptr)); });
#endif
}

void
interrupt_wait()
{
  posix::sigaction_t action{}, prior{};
  action.sigaction_handler.sa_handler = +[](int) { };
  require(posix::sigaction(posix::sig_usr1, action, &prior) == 0);
  posix::sigset_t signals{}, mask{};
  posix::sigaddset(signals, posix::sig_usr1);
  require(posix::sigprocmask(posix::sig_unblock, signals, &mask) == 0);

  event_count e;
  auto key = e.prepare_wait();
  atomic_token<bool> done(false), sent(false), rescued(false);
  auto target = posix::gettid();
  {
    auto_thread<> interrupt([&] {
      for ( int i = 0; i < 80 && !done.get(); ++i ) {
        if ( posix::tgkill(posix::getpid(), target, posix::sig_usr1) == 0 ) sent.store(true);
        sleep_for(5);
      }
      if ( !done.get() ) {
        rescued.store(true);
        e.notify_all();
      }
    });
    eventually([&] { return sent.get(); });
    timespec_t relative{ 0, 60'000'000 };
    auto start = steady_clock::now();
    e.commit_wait(key, &relative);
    done.store(true);
    require(steady_clock::now() - start >= 55);
  }
  require(posix::sigprocmask(posix::sig_setmask, mask, nullptr) == 0);
  require(posix::sigaction(posix::sig_usr1, prior, nullptr) == 0);
  require(!rescued.get());
}

void
permit_debt()
{
  basic_semaphore s(-2);
  s.flag();
  s.flag();
  require(s.value() == 0 && !s.try_wait());
  atomic_token<bool> entered(false);
  {
    auto_thread<> waiter([&] {
      s.wait();
      entered.store(true);
    });
    eventually([&] { return s.value() == -1; });
    sleep_for(10);
    require(!entered.get());
    s.flag();
  }
  require(entered.get() && s.value() == 0);
  {
    auto_thread<> waiter([&] { s.wait(); });
    eventually([&] { return s.value() == -1; });
    s.abort();
  }
  s.reset(1);
  auto *alias = &s;
  s = micron::move(*alias);
  require(s.try_wait() && !s.try_wait());
}

}      // namespace

int
main()
{
  using namespace micron;
  sb::test_case("false predicates short-circuit in the correct direction");
  {
    int calls = 0;
    until_any_false([] { return false; }, [&] { return ++calls < 4; });
    require(calls == 0);
    until_all_false([] { return false; }, [&] { return ++calls < 4; });
    require(calls == 4);
    int target = 0;
    require(expect(1, 1, [&](int &&v) { target = v; }, 13));
    require(target == 13);
  }
  sb::end_test_case();

  sb::test_case("channel transfers a live element once and preserves its count on failed construction");
  channel_ownership();
  require(item::live == 0);
  sb::end_test_case();

#if defined(__micron_exceptions)
  sb::test_case("throwing value operations release their inlet, failed defer move keeps its owner");
  cell_unwind<mutex_inlet<item>>();
  cell_unwind<queuing_inlet<item>>();
  require(item::live == 0);
  {
    int calls = 0;
    bool fail = false;
    {
      auto guard = __make_defer(action(&calls, &fail));
      fail = true;
      sb::require_throw([&] { auto other = micron::move(guard); });
    }
    require(calls == 1);
  }
  sb::end_test_case();
#endif

  sb::test_case("contract completion owns the final handoff, even during satisfy and move");
  contract_lifetime();
  contract_result();
  sb::end_test_case();

  sb::test_case("async drains owned work and when forwards a move-only argument");
  async_ownership();
  sb::end_test_case();

  sb::test_case("an interrupted event wait keeps its original deadline");
  interrupt_wait();
  require(micron::await() == -error::invalid_arg);
  {
    posix::sigset_t signals{}, mask{}, empty{}, observed{};
    posix::sigaddset(signals, posix::sig_usr2);
    require(posix::sigprocmask(posix::sig_block, signals, &mask) == 0);
    require(posix::raise(posix::sig_usr2) == 0);
    require(micron::await(posix::sig_usr2) == 0);
    require(posix::sigprocmask(posix::sig_block, empty, &observed) == 0);
    require(posix::sigismember(observed, posix::sig_usr2) == 1);
    require(posix::sigprocmask(posix::sig_setmask, mask, nullptr) == 0);
  }
  require(!can_wait(posix::getpid()));
  sb::end_test_case();

  sb::test_case("a paid semaphore deficit leaves no latent permits");
  permit_debt();
  sb::end_test_case();

  sb::test_case("futex publication and non-word lock sentinels");
  {
    u32 ready = 0;
    int data = 0;
    auto_thread<> worker([&] {
      data = 67;
      release_futex(&ready, 1u);
    });
    wait_futex(&ready, 0u);
    require(data == 67);
  }
  {
    struct pair {
      u8 prefix = 0;
      futex<u8, 3, 5> lock;
    } locks;

    atomic_token<bool> started(false);
    int data = 0;
    locks.lock.wait();
    auto_thread<> worker([&] {
      started.store(true);
      locks.lock.wait();
      ++data;
      locks.lock.release();
    });
    eventually([&] { return started.get(); });
    ++data;
    locks.lock.release();
    worker.join();
    require(data == 2);
  }
#if defined(__micron_exceptions)
  sb::require_throw([] { barrier invalid(0); });
#endif
  sb::end_test_case();

  sb::print("sync invariant checks passed");
  return 1;
}
