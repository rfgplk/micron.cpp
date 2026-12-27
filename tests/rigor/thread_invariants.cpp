//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1
#include "../../src/linux/process/fork.hpp"
#include "../../src/thread/status_thread.hpp"
#include "../../src/thread/thread.hpp"
#include "../snowball/snowball.hpp"

namespace mc = micron;

namespace
{
using flag = mc::atomic_token<bool>;

struct token {
  mc::atomic_token<int> *live;

  explicit token(mc::atomic_token<int> &n) : live(&n) { live->fetch_add(1, mc::memory_order_relaxed); }

  token(const token &t) : token(*t.live) { }

  ~token()
  {
    mc::micthread::cancel();      // cleanup itself can reach another checkpoint
    live->fetch_sub(1, mc::memory_order_relaxed);
  }
};

struct large {
  u64 data[8]{};
};

struct once {
  int value;

  explicit once(int n) : value(n) { }

  once(const once &) = delete;
  once(once &&) = default;

  int
  operator()(int &x) &&
  {
    return ++x + value;
  }
};

struct arithmetic {
  int value;

  int
  sum(int &x) const
  {
    return ++x + value;
  }
};

template<typename Thread>
void
reuse()
{
  mc::atomic_token<int> live{ 0 };
  flag ready{ false };
  auto cancelled = [&ready](token &) -> large {
    ready.store(true, mc::memory_order_release);
    mc::until_timeout(5000.0, [] {
      mc::micthread::cancel();
      return false;
    });
    return {};
  };
  Thread t(cancelled, token(live));
  sb::require(mc::until_timeout(2000.0, [&] { return ready.get(); }));
  sb::require(t.cancel() == 0 && !t.alive() && !t.stack());
  sb::require(live.get() == 0);
  auto work = [] {
    mc::micthread::cancel();
    return 42;
  };
  t[work];
  sb::require(t.template result<int>() == 42);
  sb::require(t.join() == 0 && t.template result<int>() == 42);
  auto empty = [] { };
  t[empty];
  sb::require(t.template result<int>() == 0);
  sb::require(t.join() == 0);
  int x = 1;
  t[once(40), x];
  sb::require(t.join() == 0 && x == 1 && t.template result<int>() == 42);
}

// Isolate a process-directed kill regression. The worker always exits on its own
// even if the bounded termination request fails.
bool
missed_checkpoint()
{
  int pid = mc::try_fork();
  if ( pid < 0 ) return false;
  if ( pid == 0 ) {
    flag done{ false }, ready{ false };
    mc::thread<> t([&] {
      ready.store(true);
      mc::until_timeout(5000.0, [&] { return done.get(); });
      return 73;
    });
    const auto id = t.thread_id();
    auto *stack = t.stack();
    const bool ok = mc::until_timeout(2000.0, [&] { return ready.get(); }) && t.terminate() == -mc::error::timed_out && t.alive()
                    && t.stack() == stack && id > 0 && t.thread_id() == id && t.try_join() == mc::error::busy && t.awaken() != 0;
    done.store(true);
    mc::sys_group_exit(ok && t.join() == 0 && t.stack() == nullptr && t.result<int>() == 73 ? 1 : 2);
  }
  int result = 0;
  return mc::waitpid(pid, &result, 0) == pid && mc::wifexited(result) && mc::wexitstatus(result) == 1;
}

#if defined(__micron_exceptions)
struct refused { };

struct refusing_argument {
  refusing_argument() = default;

  refusing_argument(const refusing_argument &) { throw refused{}; }
};

template<typename Thread>
void
rollback()
{
  Thread t([] { return 1; });
  refusing_argument x;
  bool rejected = false;
  auto fn = [](refusing_argument &) { };
  try {
    t[fn, x];
  } catch ( const refused & ) {
    rejected = true;
  }
  sb::require(rejected && !t.alive() && !t.stack() && !t.can_join());
  auto good = [] { return 2; };
  t[good];
  sb::require(t.join() == 0 && t.template result<int>() == 2);
}
#endif
}      // namespace

int
main()
{
#if defined(__micron_freestanding)
  sb::print("thread invariants, freestanding");
#else
  sb::print("thread invariants, hosted");
#endif
  sb::test_case("a termination timeout preserves the process and join token");
  sb::require(missed_checkpoint());
  sb::end_test_case();

  sb::test_case("cancel releases captures exactly once and resets the next launch");
  reuse<mc::thread<>>();
  reuse<mc::auto_thread<>>();
  sb::end_test_case();

  sb::test_case("join publishes member calls and clears a polled solo handle");
  arithmetic sum{ 37 };
  int x = 4;
  mc::thread<> first(&arithmetic::sum, &sum, x);
  sb::require(first.join() == 0 && first.result<int>() == 42 && x == 4);
  mc::thread<> next(mc::move(first));
  sb::require(next.result<int>() == 42 && first.result<int>() == 0);
  auto solo = mc::solo::spawn<mc::thread<>>(once(37), x);
  sb::require(mc::until_timeout(2000.0, [&] { return mc::solo::try_join(solo) == 0; }));
  sb::require(!mc::is_alive_ptr(solo) && mc::solo::try_join(solo) == -1);
  sb::end_test_case();

  sb::test_case("self join never consumes the owner's join token");
  mc::thread<> t;
  flag publish{ false };
  auto self = [&] {
    if ( !mc::until_timeout(2000.0, [&] { return publish.get(); }) ) return false;
    return t.join() == mc::error::deadlock && t.try_join() == mc::error::deadlock && t.dismiss() == mc::error::deadlock
           && t.cancel() == -mc::error::deadlock && t.terminate() == -mc::error::deadlock;
  };
  t[self];
  publish.store(true);
  sb::require(t.result<bool>() && t.join() == 0);
  sb::end_test_case();

#if defined(__micron_exceptions)
  sb::test_case("failed relaunch leaves a reusable owner");
  rollback<mc::thread<>>();
  rollback<mc::auto_thread<>>();
  sb::end_test_case();
#endif
  return 1;
}
