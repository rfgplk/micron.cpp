//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits/__abc_mt.hpp"      // autofires MICRON_ABC_MT; must precede abcmalloc

#include "../__special/coroutine"

#include "../atomic/atomic.hpp"
#include "../bits/__pause.hpp"
#include "../types.hpp"

#include "coroutine/cl_sched.hpp"

#include "frame.hpp"
#include "waiter_list.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// suspending synchronization primitives
// async_mutex, manual_reset_event, async_semaphore

namespace micron
{
namespace coro
{

class async_mutex
{

  static constexpr usize __not_locked = 1;
  static constexpr usize __locked_no_waiters = 0;
  micron::atomic_token<usize> __state{ __not_locked };

public:
  async_mutex() noexcept = default;
  async_mutex(const async_mutex &) = delete;
  async_mutex &operator=(const async_mutex &) = delete;

  struct [[nodiscard]] __lock_awaiter {
    async_mutex *__m;
    __frame_base *__frame = nullptr;
    __lock_awaiter *__next = nullptr;

    bool
    await_ready() noexcept
    {
      usize __exp = __not_locked;
      return __m->__state.compare_exchange_strong(__exp, __locked_no_waiters, memory_order_acq_rel, memory_order_acquire);
    }

    template<class P>
    bool
    await_suspend(std::coroutine_handle<P> __h) noexcept
    {
      __frame = &__h.promise();
      usize __old = __m->__state.get(memory_order_acquire);
      for ( ;; ) {
        if ( __old == __not_locked ) {
          usize __exp = __not_locked;
          if ( __m->__state.compare_exchange_weak(__exp, __locked_no_waiters, memory_order_acq_rel, memory_order_acquire) )
            return false;      // acquired uncontended after all; don't suspend
          __old = __exp;
          continue;
        }
        __next = (__old == __locked_no_waiters) ? nullptr : reinterpret_cast<__lock_awaiter *>(__old);
        usize __desired = reinterpret_cast<usize>(this);
        if ( __m->__state.compare_exchange_weak(__old, __desired, memory_order_acq_rel, memory_order_acquire) )
          return true;      // suspended; unlock() will hand us the lock
      }
    }

    void
    await_resume() const noexcept
    {
    }
  };

  __lock_awaiter
  lock() noexcept
  {
    return __lock_awaiter{ this };
  }

  bool
  try_lock() noexcept
  {
    usize __exp = __not_locked;
    return __state.compare_exchange_strong(__exp, __locked_no_waiters, memory_order_acq_rel, memory_order_acquire);
  }

  void
  unlock() noexcept
  {
    usize __old = __state.get(memory_order_acquire);
    for ( ;; ) {
      if ( __old == __locked_no_waiters ) {
        usize __exp = __locked_no_waiters;
        if ( __state.compare_exchange_weak(__exp, __not_locked, memory_order_acq_rel, memory_order_acquire) )
          return;      // no waiters: released
        __old = __exp;
        continue;
      }
      if ( __old == __not_locked ) [[unlikely]]
        __builtin_trap();
      __lock_awaiter *__head = reinterpret_cast<__lock_awaiter *>(__old);
      usize __after = (__head->__next == nullptr) ? __locked_no_waiters : reinterpret_cast<usize>(__head->__next);
      if ( __state.compare_exchange_weak(__old, __after, memory_order_acq_rel, memory_order_acquire) ) {
        __resume_waiter(__head->__frame);      // hand the lock to the popped waiter and resume it
        return;
      }
    }
  }
};

class manual_reset_event
{
  static constexpr usize __set = 1;

  micron::atomic_token<usize> __state;

public:
  explicit manual_reset_event(bool __initially_set = false) noexcept : __state(__initially_set ? __set : 0u) { }

  manual_reset_event(const manual_reset_event &) = delete;
  manual_reset_event &operator=(const manual_reset_event &) = delete;

  bool
  is_set() const noexcept
  {
    return __state.get(memory_order_acquire) == __set;
  }

  struct [[nodiscard]] __wait_awaiter {
    manual_reset_event *__e;
    __frame_base *__frame = nullptr;
    __wait_awaiter *__next = nullptr;

    bool
    await_ready() const noexcept
    {
      return __e->__state.get(memory_order_acquire) == __set;
    }

    template<class P>
    bool
    await_suspend(std::coroutine_handle<P> __h) noexcept
    {
      __frame = &__h.promise();
      usize __old = __e->__state.get(memory_order_acquire);
      for ( ;; ) {
        if ( __old == __set ) return false;
        __next = (__old == 0u) ? nullptr : reinterpret_cast<__wait_awaiter *>(__old);
        usize __desired = reinterpret_cast<usize>(this);
        if ( __e->__state.compare_exchange_weak(__old, __desired, memory_order_acq_rel, memory_order_acquire) ) return true;
      }
    }

    void
    await_resume() const noexcept
    {
    }
  };

  __wait_awaiter
  operator co_await() noexcept
  {
    return __wait_awaiter{ this };
  }

  void
  set() noexcept
  {
    usize __old = __state.swap(__set, memory_order_acq_rel);
    if ( __old == __set || __old == 0u ) return;
    __wait_awaiter *__w = reinterpret_cast<__wait_awaiter *>(__old);
    while ( __w != nullptr ) {
      __wait_awaiter *__nx = __w->__next;
      __resume_waiter(__w->__frame);
      __w = __nx;
    }
  }

  void
  reset() noexcept
  {
    usize __exp = __set;
    __state.compare_exchange_strong(__exp, 0u, memory_order_acq_rel, memory_order_acquire);
  }
};

class async_semaphore
{
public:
  struct __acq_awaiter;

private:
  micron::atomic_token<i64> __count;
  __acq_awaiter *__whead = nullptr;
  micron::atomic_token<u32> __wlk{ 0 };
  micron::atomic_token<u32> __aborted{ 0 };

  void
  __lock() noexcept
  {
    u32 __e = 0;
    while ( !__wlk.compare_exchange_weak(__e, 1u, memory_order_acq_rel, memory_order_acquire) ) {
      __e = 0;
      __cpu_pause();
    }
  }

  void
  __unlock() noexcept
  {
    __wlk.store(0u, memory_order_release);
  }

public:
  explicit async_semaphore(i64 __init = 0) noexcept : __count(__init) { }

  async_semaphore(const async_semaphore &) = delete;
  async_semaphore &operator=(const async_semaphore &) = delete;

  struct [[nodiscard]] __acq_awaiter {
    async_semaphore *__s;
    __acq_awaiter *__next = nullptr;
    __frame_base *__frame = nullptr;
    bool __has_permit = false;

    bool
    await_ready() noexcept
    {
      if ( (__has_permit = __s->try_acquire()) ) return true;
      if ( !__s->__aborted.get(memory_order_acquire) ) return false;
      __has_permit = __s->try_acquire();
      return true;
    }

    template<class P>
    bool
    await_suspend(std::coroutine_handle<P> __h) noexcept
    {
      __frame = &__h.promise();
      __s->__lock();
      // NOTE: a release or abort may have beaten waiter registration
      if ( (__has_permit = __s->try_acquire()) || __s->__aborted.get(memory_order_relaxed) ) {
        __s->__unlock();
        return false;
      }
      __next = __s->__whead;
      __s->__whead = this;
      __s->__unlock();
      return true;
    }

    bool
    await_resume() const noexcept
    {
      return __has_permit;
    }
  };

  __acq_awaiter
  acquire() noexcept
  {
    return __acq_awaiter{ this };
  }

  bool
  try_acquire() noexcept
  {
    return try_acquire_many(1) != 0;
  }

  i64
  try_acquire_many(i64 __n) noexcept
  {
    if ( __n <= 0 ) return 0;
    i64 __old = __count.get(memory_order_acquire);
    while ( __old > 0 ) {
      const i64 __take = (__old < __n) ? __old : __n;
      if ( __count.compare_exchange_weak(__old, __old - __take, memory_order_acq_rel, memory_order_acquire) ) return __take;
    }
    return 0;
  }

  void
  abort() noexcept
  {
    __seal(false);
  }

  // NOTE: a closing channel keeps permits for items already published
  void
  __seal(bool __drain) noexcept
  {
    __lock();
    if ( !__drain ) __count.store(0, memory_order_release);
    __aborted.store(1, memory_order_release);
    __acq_awaiter *__list = __whead;
    __whead = nullptr;
    __unlock();
    __resume(__list, false);
  }

  bool
  __sealed() const noexcept
  {
    return __aborted.get(memory_order_acquire) != 0;
  }

  void
  release(i64 __n = 1) noexcept
  {
    __post(__n, false);
  }

  void
  __refund(i64 __n) noexcept
  {
    __post(__n, true);
  }

private:
  // NOTE: a positive count excludes queued waiters
  bool
  __add_available(i64 __old, i64 __n) noexcept
  {
    constexpr i64 __max_count = 0x7fffffffffffffffLL;
    while ( __old > 0 ) {
      if ( __count.compare_exchange_weak(__old, __old > __max_count - __n ? __max_count : __old + __n, memory_order_release,
                                         memory_order_relaxed) )
        return true;
    }
    return false;
  }

  void
  __post(i64 __n, bool __refund_reserved) noexcept
  {
    if ( __n <= 0 ) return;
    if ( !__refund_reserved && __aborted.get(memory_order_acquire) ) return;
    if ( __add_available(__count.get(memory_order_relaxed), __n) ) return;
    __lock();
    if ( !__refund_reserved && __aborted.get(memory_order_relaxed) ) {
      __unlock();
      return;
    }

    const i64 __initial = __count.get(memory_order_relaxed);
    if ( __initial < 0 ) {
      __n += __initial;
      if ( __n <= 0 ) {
        __count.store(__n, memory_order_release);
        __unlock();
        return;
      }
    }

    __acq_awaiter *__list = __whead;
    __acq_awaiter **__tail = &__list;
    while ( __n > 0 && *__tail ) {
      __tail = &(*__tail)->__next;
      --__n;
    }
    __whead = *__tail;
    *__tail = nullptr;
    // NOTE: only the lock holder can move the count from nonpositive to positive
    if ( __n > 0 && __add_available(__initial, __n) ) {
      __unlock();
      return;
    }
    __count.store(__n, memory_order_release);
    __unlock();
    __resume(__list, true);
  }

  static void
  __resume(__acq_awaiter *__list, bool __granted) noexcept
  {
    while ( __list != nullptr ) {
      __acq_awaiter *__next = __list->__next;
      __list->__has_permit = __granted;
      __resume_waiter(__list->__frame);
      __list = __next;
    }
  }
};

};      // namespace coro
};      // namespace micron
