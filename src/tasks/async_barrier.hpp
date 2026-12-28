//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits/__abc_mt.hpp"      // autofires MICRON_ABC_MT; must precede abcmalloc

#include "../__special/coroutine"

#include "../atomic/atomic.hpp"
#include "../types.hpp"

#include "waiter_list.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// a reusable (cyclic) barrier

namespace micron
{
namespace coro
{

class async_barrier
{
  const u32 __threshold;
  u32 __count;
  waiter_list __waiters;

public:
  explicit async_barrier(u32 __n) noexcept : __threshold(__n), __count(__n) { }

  async_barrier(const async_barrier &) = delete;
  async_barrier &operator=(const async_barrier &) = delete;

  struct [[nodiscard]] __arrive_awaiter {
    async_barrier *__b;
    waiter_node __node{};

    bool
    await_ready() noexcept
    {
      return __b->__threshold <= 1;
    }

    template<class P>
    bool
    await_suspend(std::coroutine_handle<P> __h) noexcept
    {
      __node.__frame = &__h.promise();
      waiter_node *__ready = nullptr;
      // NOTE: register each arrival and detach the completed generation under one lock
      const bool __park = __b->__waiters.__under_lock([this, &__ready](waiter_node *&__head) {
        if ( --__b->__count ) {
          __node.__next = __head;
          __head = &__node;
          return true;
        }
        __b->__count = __b->__threshold;
        __ready = __head;
        __head = nullptr;
        return false;
      });
      __wake_all(__ready);
      return __park;
    }

    void
    await_resume() const noexcept
    {
    }
  };

  __arrive_awaiter
  arrive_and_wait() noexcept
  {
    return __arrive_awaiter{ this };
  }
};

};      // namespace coro
};      // namespace micron
