//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/__special/coroutine"
#include "../snowball/snowball.hpp"

namespace
{

[[gnu::noinline]] bool
exercise_noop(std::coroutine_handle<> h)
{
  h.resume();
  h.destroy();
  h();
  return !h.done();
}

struct probe {
  struct promise_type {
    promise_type *operator&() = delete;

    probe
    get_return_object() noexcept
    {
      return { std::coroutine_handle<promise_type>::from_promise(*this) };
    }

    std::suspend_always
    initial_suspend() noexcept
    {
      return {};
    }

    std::suspend_always
    final_suspend() noexcept
    {
      return {};
    }

    void
    return_void() noexcept
    {
    }

    void
    unhandled_exception() noexcept
    {
      __builtin_trap();
    }
  };
  std::coroutine_handle<promise_type> handle;
};

probe
make_probe()
{
  co_return;
}

}

int
main()
{
  sb::test_case("erased noop handles use the coroutine calling convention");
  sb::require(exercise_noop(std::noop_coroutine()));
  sb::end_test_case();

  sb::test_case("promise lookup ignores overloaded address operators");
  auto h = make_probe().handle;
  auto &promise = h.promise();
  static_assert(noexcept(decltype(h)::from_promise(promise)));
  sb::require(decltype(h)::from_promise(promise) == h);
  h.resume();
  sb::require(h.done());
  h.destroy();
  sb::end_test_case();
  return 1;
}
