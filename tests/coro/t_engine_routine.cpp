//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/tasks/coroutine/routine.hpp"
#include "../snowball/snowball.hpp"

namespace coro = micron::coro;

struct owned {
  int *count;

  explicit owned(int *p) : count(p) { }

  owned(owned &&o) noexcept : count(o.count) { o.count = nullptr; }

  ~owned()
  {
    if ( count ) ++*count;
  }

  int
  operator()(owned &&) &&
  {
    coro::yield();
    return 17;
  }

  int
  read() const
  {
    return *count;
  }
};

#if defined(__micron_exceptions)
struct throwing_result {
  int *count;

  explicit throwing_result(int *p) : count(p) { }

  [[noreturn]] throwing_result(throwing_result &&) { throw 7; }

  ~throwing_result() { ++*count; }
};
#endif

int
main()
{
  static int errors = 0;
  sb::check_callback([] { ++errors; });
  sb::test_case("suspended and completed routines drop launch state once");
  {
    int drops = 0;
    auto first = coro::launch(owned(&drops), owned(&drops));
    sb::check(drops == 0);
    first.dismiss();
    sb::check(drops == 2);
    auto second = coro::launch(owned(&drops), owned(&drops));
    sb::check(second.result() == 17);
    sb::check(drops == 4);
    second.dismiss();
    sb::check(drops == 4);
    owned value(&drops);
    sb::check(coro::spin(&owned::read, &value).result() == 4);
  }
  sb::end_test_case();

  sb::test_case("discarded stacks recycle without resuming the suspended body");
  {
    int calls = 0;
    for ( int i = 0; i < 128; ++i ) {
      auto r = coro::spin<int>([&] {
        int slots[257]{};
        slots[i] = i;
        coro::yield(slots[i]);
        ++calls;
        coro::yield(slots[i] + 1);
      });
      const auto *value = r.jump();
      sb::check(value && *value == i);
      if ( i & 1 ) {
        value = r.jump();
        sb::check(value && *value == i + 1);
      }
      r.dismiss();
      sb::check(calls == (i + 1) / 2);
    }
  }
  sb::end_test_case();

  sb::test_case("a const routine can borrow both mutable and const values");
  {
    auto r = coro::spin<const int>([] {
      int a = 1;
      const int b = 2;
      coro::yield(a);
      coro::yield(b);
    });
    const auto *value = r.jump();
    sb::check(value && *value == 1);
    value = r.jump();
    sb::check(value && *value == 2);
    sb::check(!r.jump() && r.done());
  }
  sb::end_test_case();

#if defined(__micron_exceptions)
  sb::test_case("mismatched and const yields cannot produce mutable pointers");
  {
    auto r = coro::spin<int>([] {
      coro::yield(u64{ 17 });
      const int x = 1;
      coro::yield(x);
      coro::yield(9);
    });
    for ( int i = 0; i < 2; ++i ) {
      bool threw = false;
      try {
        (void)r.jump();
      } catch ( ... ) {
        threw = true;
      }
      sb::check(threw && !r.value());
    }
    const auto *value = r.jump();
    sb::check(value && *value == 9);
    r.finish();
  }
  sb::end_test_case();

  sb::test_case("a throwing result move leaves the object available for cleanup");
  {
    int drops = 0;
    auto r = coro::launch([&] { return throwing_result(&drops); });
    bool threw = false;
    try {
      (void)r.result();
    } catch ( ... ) {
      threw = true;
    }
    sb::check(threw && drops == 0);
    r.dismiss();
    sb::check(drops == 1);
  }
  sb::end_test_case();
#endif
  micron::fiber::drain_freelist();
  sb::require(errors == 0);
  return 1;
}
