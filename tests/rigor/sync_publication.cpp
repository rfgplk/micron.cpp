//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1

#include "../../src/std.hpp"
#include "../../src/sync/futex_future.hpp"
#include "../../src/sync/latch.hpp"
#include "../../src/sync/promises.hpp"
#include "../../src/thread/thread_types/auto_thread.hpp"

#include "../snowball/snowball.hpp"

namespace
{
using namespace micron;
using sb::require;

struct observed {
  int value = 0;
  observed *operator&() = delete;
};

template<template<typename> class Promise>
void
publication()
{
  Promise<int> source;
  auto first = source.get_future();
  require(first.wait_for(0) == future_status::timeout);
  require(first.wait_for(1) == future_status::timeout);
  auto consumer = micron::move(first);
  require(!first.valid() && consumer.valid());
  Promise<int> producer(micron::move(source));

  int payload = 0;
  {
    auto_thread<> worker([&] {
      payload = 1234;
      producer.set_value(42);
    });
    require(consumer.wait_for(10000) == future_status::ready);
    require(payload == 1234);
    require(consumer.get() == 42);
  }

  Promise<void> abandon;
  auto old = abandon.get_future();
  Promise<void> replacement;
  auto current = replacement.get_future();
  abandon = micron::move(replacement);
  require(old.wait_for(0) == future_status::ready);
  require(current.wait_for(0) == future_status::timeout);
  abandon.set_value();
  require(current.wait_for(0) == future_status::ready);
  current.get();

#if defined(__micron_exceptions)
  sb::require_throw([&] { (void)source.get_future(); });
  sb::require_throw([&] { source.set_value(9); });
  sb::require_throw([&] { source.set_exception(); });
  sb::require_throw([&] { (void)producer.get_future(); });
  sb::require_throw([&] { (void)consumer.get(); });
  sb::require_throw([&] { (void)replacement.get_future(); });
  sb::require_throw([&] { replacement.set_value(); });
  sb::require_throw([&] { replacement.set_exception(); });
  sb::require_throw([&] { abandon.set_value(); });
  sb::require_throw([&] { abandon.set_exception(); });
  sb::require_throw([&] { old.get(); });
  sb::require_throw([&] { current.get(); });
#endif
}

template<template<typename> class Promise>
void
reentrant_value()
{
  struct value {
    void *owner;
    unsigned *checks;
    future_status (*probe)(void *);

    value(void *p, unsigned *n, future_status (*fn)(void *)) : owner(p), checks(n), probe(fn) { }

    value(const value &o) : value(o.owner, o.checks, o.probe)
    {
      if ( probe(owner) == future_status::timeout ) *checks |= 1;
    }

    value(value &&o) : value(o.owner, o.checks, o.probe)
    {
      if ( probe(owner) == future_status::ready ) *checks |= 2;
    }
  };

  Promise<value> p;
  auto f = p.get_future();
  unsigned checks = 0;
  value v(&f, &checks, [](void *ptr) { return static_cast<decltype(f) *>(ptr)->wait_for(0); });
  p.set_value(v);
  require(checks == 1);
  (void)f.get();
  require(checks == 3);
}

struct callback {
  atomic_token<int> hits{ 0 };
};

void
fire(usize token)
{
  reinterpret_cast<callback *>(token)->hits.fetch_add(1, memory_order::release);
}

void
fire_twice(usize token)
{
  reinterpret_cast<callback *>(token)->hits.fetch_add(2, memory_order::release);
}

template<class T>
void
multiple_waiters()
{
  callback a, b, c;
  futex_promise<T> p;
  auto f = p.get_future();
  auto *state = f.__shared();
  require(!state->__arm_waiter(reinterpret_cast<usize>(&a), fire));
  require(!state->__arm_waiter(reinterpret_cast<usize>(&b), fire_twice));
  require(!state->__arm_waiter(reinterpret_cast<usize>(&c), fire));
  if constexpr ( micron::is_void_v<T> )
    p.set_value();
  else
    p.set_value(10);
  require(state->__arm_waiter(reinterpret_cast<usize>(&a), fire));
  require(a.hits.get() == 1 && b.hits.get() == 2 && c.hits.get() == 1);
  (void)f.get();
}

void
race_waiter()
{
  constexpr int rounds = 128;
  futex_promise<int> promises[rounds];
  callback events[rounds];
  barrier start(2);
  {
    auto_thread<> producer([&] {
      for ( int i = 0; i < rounds; ++i ) {
        start.arrive_and_wait();
        promises[i].set_value(i);
      }
    });
    for ( int i = 0; i < rounds; ++i ) {
      auto f = promises[i].get_future();
      const auto tok = reinterpret_cast<usize>(&events[i]);
      start.arrive_and_wait();
      if ( f.__shared()->__arm_waiter(tok, fire) ) fire(tok);
      require(f.get() == i);
    }
  }
  for ( auto &event : events ) require(event.hits.get() == 1);
}

#if defined(__micron_exceptions)
struct fragile {
  static inline int live = 0;
  bool fail;

  explicit fragile(bool fail) : fail(fail) { ++live; }

  fragile(const fragile &o) : fail(o.fail)
  {
    if ( fail ) throw 1;
    ++live;
  }

  ~fragile() { --live; }
};

template<template<typename> class Promise>
void
failed_construction()
{
  Promise<fragile> p;
  auto f = p.get_future();
  fragile v(true);
  sb::require_throw([&] { p.set_value(v); });
  require(f.wait_for(0) == future_status::timeout && fragile::live == 1);
  v.fail = false;
  p.set_value(v);
  sb::require_throw([&] { p.set_value(v); });
  sb::require_throw([&] { p.set_exception(); });
  require(fragile::live == 2);
  require(!f.get().fail);
}

template<class Promise>
void
message_lifetime()
{
  bool caught = false;
  try {
    Promise p;
    auto f = p.get_future();
    char message[] = "custom";
    p.set_exception(message);
    message[0] = 'X';
    sb::require_throw([&] { p.set_exception("later"); });
    (void)f.get();
    require(false);
  } catch ( const broken_promise &e ) {
    caught = true;
    require(e.what()[0] == 'c' && e.what()[5] == 'm' && e.what()[6] == '\0');
  }
  require(caught);
}

template<template<typename> class Promise>
void
race_producers()
{
  Promise<int> p;
  auto f = p.get_future();
  barrier b(2);
  atomic_token<unsigned> accepted{ 0 }, rejected{ 0 };
  auto publish = [&](unsigned i) {
    b.arrive_and_wait();
    try {
      p.set_value(static_cast<int>(i));
      accepted.fetch_or(i, memory_order::relaxed);
    } catch ( const except::future_error & ) {
      rejected.fetch_or(i, memory_order::relaxed);
    }
  };
  {
    auto_thread<> one(publish, 1u);
    auto_thread<> two(publish, 2u);
  }
  require((accepted.get() == 1 && rejected.get() == 2) || (accepted.get() == 2 && rejected.get() == 1));
  require(f.get() == static_cast<int>(accepted.get()));
}
#endif

}      // namespace

int
main()
{
  using namespace micron;
  static_assert(__is_trivially_copyable(broken_promise) && sizeof(broken_promise) == sizeof(const char *));
  sb::test_case("value and void futures publish, move, abandon, and retrieve once");
  publication<promise>();
  publication<futex_promise>();
  sb::end_test_case();

  sb::test_case("constructors can inspect readiness during publication and retrieval");
  reentrant_value<promise>();
  reentrant_value<futex_promise>();
  sb::end_test_case();

  sb::test_case("reference identity and the no-deadline wait");
  {
    observed item{ 13 };
    promise<observed &> p;
    auto f = p.get_future();
    p.set_value(item);
    require(f.wait_until() == future_status::ready);
    require(__builtin_addressof(f.get()) == __builtin_addressof(item));
    promise<int> pi;
    auto fi = pi.get_future();
    pi.set_value(42);
    require(fi.wait_until() == future_status::ready && fi.get() == 42);
    promise<void> pv;
    auto fv = pv.get_future();
    pv.set_value();
    require(fv.wait_until() == future_status::ready);
    fv.get();
  }
  sb::end_test_case();

  sb::test_case("pending coroutine callbacks keep their own tokens and resume functions");
  multiple_waiters<int>();
  multiple_waiters<void>();
  race_waiter();
  sb::end_test_case();

#if defined(__micron_exceptions)
  sb::test_case("failed construction releases the reservation and duplicate publication preserves the first result");
  failed_construction<promise>();
  require(fragile::live == 0);
  failed_construction<futex_promise>();
  require(fragile::live == 0);
  race_producers<promise>();
  race_producers<futex_promise>();
  sb::end_test_case();

  sb::test_case("custom errors outlive producer text and shared state during unwinding");
  message_lifetime<promise<int>>();
  message_lifetime<promise<int &>>();
  message_lifetime<promise<void>>();
  message_lifetime<futex_promise<int>>();
  message_lifetime<futex_promise<void>>();
  sb::end_test_case();
#endif

  sb::print("sync publication checks passed");
  return 1;
}
