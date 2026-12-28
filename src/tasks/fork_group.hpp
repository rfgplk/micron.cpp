//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits/__abc_mt.hpp"      // autofires MICRON_ABC_MT; must precede abcmalloc

#include "../atomic/atomic.hpp"
#include "../types.hpp"

#include "coroutine/cl_sched.hpp"

#include "cancellation.hpp"
#include "fork_join.hpp"
#include "task.hpp"
#include "waiter_list.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// dynamic task groups (Go/WaitGroup inspired)
//
// a fork_group owns its own completion counter, so you can spawn() incrementally and co_await join() from
// any frame; each spawned task runs as an independent root on the pool

namespace micron
{
namespace coro
{

class fork_group
{
  struct __join_node: waiter_node {
    mutable bool __failed = false;
  };

  i64 __outstanding = 0;
  bool __failed = false;
  mutable waiter_list __joiners;
  micron::atomic_token<u32> __cancelled{ 0 };

  bool
  __ready(bool &__error) noexcept
  {
    if ( __outstanding ) return false;
    __error = __failed;
    __failed = false;
    return true;
  }

  void
  __finish(bool __error) noexcept
  {
    bool __failed_batch = false;
    // NOTE: an observer of zero may immediately destroy this group
    auto *__list = __joiners.__under_lock([&](waiter_node *&__head) -> waiter_node * {
      __failed |= __error;
      if ( --__outstanding || !__head ) return nullptr;
      __failed_batch = __failed;
      __failed = false;
      waiter_node *__ready = __head;
      __head = nullptr;
      return __ready;
    });
    while ( __list ) {
      auto *__next = __list->__next;
      static_cast<__join_node *>(__list)->__failed = __failed_batch;
      __wake_one(__list);
      __list = __next;
    }
  }

  template<class... Ts> struct __group_bridge {
    struct promise_type: __frame_base {
      fork_group *__owner = nullptr;
      bool __error = false;

      __group_bridge
      get_return_object() noexcept
      {
        auto __h = std::coroutine_handle<promise_type>::from_promise(*this);
        this->__self = __h;
        return { __h };
      }

      std::suspend_always
      initial_suspend() noexcept
      {
        return {};
      }

      struct __final_awaiter: std::suspend_always {
        void
        await_suspend(std::coroutine_handle<promise_type> __h) const noexcept
        {
          fork_group *__group = __h.promise().__owner;
          const bool __error = __h.promise().__error;
          // NOTE: release the task callable and its arguments before waking joiners
          __h.destroy();
          __group->__finish(__error);
        }
      };

      __final_awaiter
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
        __error = true;
      }

      static void *
      operator new(usize __n) noexcept
      {
        usize __alignment = micron::fiber::__frame_align;
        ((__alignment = alignof(Ts) > __alignment ? alignof(Ts) : __alignment), ...);
        return micron::fiber::__frame_alloc_aligned(__n, __alignment);
      }

      static void
      operator delete(void *__p, usize __n) noexcept
      {
        micron::fiber::__frame_free(__p, __n);
      }

      static __group_bridge
      get_return_object_on_allocation_failure() noexcept
      {
        return {};
      }
    };

    std::coroutine_handle<promise_type> __h{};
  };

  template<class Fn, class... Args>
  static __group_bridge<Fn, Args...>
  __launch(const micron::atomic_token<u32> *__flag, Fn __fn, Args... __args)
  {
    auto __child = __fn(micron::move(__args)...);
    if ( __child.valid() ) __child.handle().promise().__cancel = __flag;
    co_await micron::move(__child);
  }

public:
  fork_group() noexcept = default;
  fork_group(const fork_group &) = delete;
  fork_group &operator=(const fork_group &) = delete;

  void
  __complete() noexcept
  {
    __finish(false);
  }

  [[nodiscard]] i64
  outstanding() const noexcept
  {
    return __joiners.__under_lock([this](waiter_node *) { return __outstanding; });
  }

  void
  request_cancel() noexcept
  {
    __request_cancel(__cancelled);
  }

  [[nodiscard]] bool
  cancelled() const noexcept
  {
    return __cancelled.get(memory_order_acquire) != 0u;
  }

  [[nodiscard]] cancellation_token
  token() const noexcept
  {
    return cancellation_token(&__cancelled);
  }

  template<class Fn, class... Args>
  void
  spawn(Fn __fn, Args... __args)
  {
    start_coroutine_runtime();
    auto __b = __launch(&__cancelled, micron::move(__fn), micron::move(__args)...);
    if ( !__b.__h ) [[unlikely]]
      __raise_eventual("micron::fork_group: bridge allocation failed");
    __b.__h.promise().__owner = this;
    __joiners.__under_lock([this](waiter_node *) { return ++__outstanding; });
    __atomic_load_n(&__global_engine, __ATOMIC_ACQUIRE)->submit(&__b.__h.promise());
  }

  struct [[nodiscard]] __join_awaiter {
    fork_group *__g;
    __join_node __node{};

    bool
    await_ready() const noexcept
    {
      return __g->__joiners.__under_lock([this](waiter_node *) { return __g->__ready(__node.__failed); });
    }

    template<class P>
    bool
    await_suspend(std::coroutine_handle<P> __h) noexcept
    {
      __node.__frame = &__h.promise();
      return __g->__joiners.push_unless(&__node, [this]() { return __g->__ready(__node.__failed); });
    }

    void
    await_resume() const
    {
      if ( __node.__failed ) [[unlikely]]
        __raise_eventual("micron::fork_group: child failed");
    }
  };

  __join_awaiter
  join() noexcept
  {
    return __join_awaiter{ this };
  }
};

};      // namespace coro
};      // namespace micron
