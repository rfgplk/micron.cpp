//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../atomic/atomic.hpp"
#include "../chrono.hpp"
#include "../defs.hpp"
#include "../except.hpp"
#include "../memory/actions.hpp"
#include "../mutex/locks.hpp"
#include "../types.hpp"

#include "futex.hpp"
#include "future.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// futex_shared_state<T> + futex_future<T> / futex_promise<T>
//
// futex backed alternative to future.hpp's spin wait shared_state

// NOTE: separate file so we don't mess with include spaghetti

namespace micron
{

template<class T> class futex_future;
template<class T> class futex_promise;

// Keep the futex word strictly 0/1. Reserve publication separately so that
// construction, including failed construction, cannot expose an incomplete T.
struct __futex_claims {
  atomic_token<u8> used{ 0 };

  enum : u8 { future = 1, producer = 2, consumer = 4 };

  bool
  take(u8 bit) noexcept
  {
    return !(used.fetch_or(bit, memory_order::acq_rel) & bit);
  }

  void
  retry() noexcept
  {
    used.fetch_and(static_cast<u8>(~producer), memory_order::release);
  }
};

// The first coroutine registration stays inline. An outstanding when_any
// registration can overlap another await on a losing future.
class __futex_waiters
{
  using resume_fn = void (*)(usize);
  static constexpr usize ready = 1;
  static constexpr usize busy = static_cast<usize>(-1);
  atomic_token<usize> token{ 0 };
  resume_fn resume = nullptr;

  struct extra {
    usize id;
    resume_fn fn;
    usize next;
    resume_fn next_fn;
  };

  static void
  drain(usize id)
  {
    release_chain(id, true);
  }

  static void
  release_chain(usize id, bool fire)
  {
    for ( ;; ) {
      auto *node = reinterpret_cast<extra *>(id);
      const auto entry = *node;
      delete node;
      if ( fire ) entry.fn(entry.id);
      if ( entry.next_fn != drain ) {
        if ( fire && entry.next_fn ) entry.next_fn(entry.next);
        return;
      }
      id = entry.next;
    }
  }

  usize
  lock() noexcept
  {
    for ( ;; ) {
      usize old = token.get(memory_order::acquire);
      if ( old == ready ) return ready;
      if ( old != busy && token.compare_exchange_weak(old, busy, memory_order::acquire, memory_order::relaxed) ) return old;
      __cpu_pause();
    }
  }

public:
  ~__futex_waiters()
  {
    const auto id = token.get(memory_order::relaxed);
    if ( id != ready && resume == drain ) release_chain(id, false);
  }

  bool
  arm(usize id, resume_fn fn) noexcept
  {
    const usize old = lock();
    if ( old == ready ) return true;
    if ( old || id <= ready || id == busy ) {
      id = reinterpret_cast<usize>(new extra{ id, fn, old, resume });
      fn = drain;
    }
    resume = fn;
    token.store(id, memory_order::release);
    return false;
  }

  // NOTE: remove an abandoned suspension before its producer takes the callback chain
  void
  disarm(usize id, resume_fn fn) noexcept
  {
    usize old = lock();
    if ( old == ready ) return;
    usize *link = &old;
    resume_fn *callback = &resume;
    while ( *callback == drain ) {
      auto *node = reinterpret_cast<extra *>(*link);
      if ( node->id == id && node->fn == fn ) {
        *link = node->next;
        *callback = node->next_fn;
        delete node;
        token.store(old, memory_order::release);
        return;
      }
      link = &node->next;
      callback = &node->next_fn;
    }
    if ( *link == id && *callback == fn ) {
      *link = 0;
      *callback = nullptr;
    }
    token.store(old, memory_order::release);
  }

  void
  wake() noexcept
  {
    const usize old = lock();
    if ( old == ready ) return;
    auto fn = resume;
    token.store(ready, memory_order::release);
    if ( old ) fn(old);
  }
};

inline future_status
__futex_wait_for(atomic_token<u32> &ready, fduration_t ms)
{
  if ( ready.get(memory_order::acquire) ) return future_status::ready;
  if ( !(ms > 0) ) return future_status::timeout;
  // Bound the conversion to FreeBSD's signed nanosecond range.
  constexpr f64 limit = sizeof(posix::time_t) == 4 ? 2147483647000.0 : 9.0e12;
  if ( ms > limit ) ms = limit;
  const auto sec = static_cast<posix::time_t>(ms / 1000.0);
  const auto nsec = static_cast<slong_t>((ms - static_cast<f64>(sec) * 1000.0) * 1.0e6);
  timespec_t deadline{};
  if ( !micron::__futex_deadline(deadline, { sec, nsec }) ) return future_status::timeout;
  while ( !ready.get(memory_order::acquire) ) {
    auto r = micron::__futex(ready.ptr(), futex_wait_bitset | futex_private_flag, 0u, &deadline, nullptr, 0xffffffffu);
    if ( r < 0 && r != -error::try_again && r != -error::interrupted ) break;
  }
  return ready.get(memory_order::acquire) ? future_status::ready : future_status::timeout;
}

template<class T> class futex_shared_state
{
  mutable micron::atomic_token<u32> __rdy{ 0 };      // 0 = pending, 1 = ready (the futex word)
  micron::atomic_token<usize> refs;
  bool has_exception;
  __futex_claims claims;
  __future_message exc_msg;

  union storage_t {
    char dummy;
    T value;

    storage_t() : dummy(0) { }

    ~storage_t() { }
  } storage;

  __futex_waiters waiters;

public:
  futex_shared_state() : refs(1), has_exception(false) { }

  ~futex_shared_state()
  {
    if ( __rdy.get(memory_order_acquire) == 1 && !has_exception ) storage.value.~T();
  }

  futex_shared_state(const futex_shared_state &) = delete;
  futex_shared_state &operator=(const futex_shared_state &) = delete;

  void
  __take_future()
  {
    if ( !claims.take(__futex_claims::future) ) exc<except::future_error>("future already retrieved");
    __acquire();
  }

  void
  __acquire() noexcept
  {
    refs.fetch_add(1, memory_order::relaxed);
  }

  bool
  __release() noexcept
  {
    return refs.sub_fetch(1, memory_order::acq_rel) == 0;
  }

  void
  wait() const
  {
    while ( __rdy.get(memory_order_acquire) == 0 ) micron::wait_futex(__rdy.ptr(), 0u);
  }

  future_status
  wait_for(fduration_t __ms) const
  {
    return __futex_wait_for(__rdy, __ms);
  }

  template<class... Args>
  void
  set_value(Args &&...args)
  {
    if ( !claims.take(__futex_claims::producer) ) exc<except::future_error>("promise already satisfied");
#if defined(__micron_exceptions)
    try {
      ::new (static_cast<void *>(__builtin_addressof(storage.value))) T(micron::forward<Args>(args)...);
    } catch ( ... ) {
      claims.retry();
      throw;
    }
#else
    ::new (static_cast<void *>(__builtin_addressof(storage.value))) T(micron::forward<Args>(args)...);
#endif
    has_exception = false;
    micron::release_futex(__rdy.ptr(), 1u, 0x7fffffffu);      // release-store ready + wake all thread waiters
    waiters.wake();                                           // resume a coroutine waiter, if any
  }

  bool
  __try_set_exception(const char *msg) noexcept
  {
    if ( !claims.take(__futex_claims::producer) ) return false;
    exc_msg.assign(msg);
    has_exception = true;
    micron::release_futex(__rdy.ptr(), 1u, 0x7fffffffu);
    waiters.wake();
    return true;
  }

  void
  set_exception(const char *msg) noexcept
  {
    (void)__try_set_exception(msg);
  }

  bool
  __arm_waiter(usize __tok, void (*__res)(usize)) noexcept
  {
    return waiters.arm(__tok, __res);
  }

  void
  __disarm_waiter(usize __tok, void (*__res)(usize)) noexcept
  {
    waiters.disarm(__tok, __res);
  }

  T
  get()
  {
    wait();
    if ( !claims.take(__futex_claims::consumer) ) exc<except::future_error>("future already retrieved");
    if ( has_exception ) __throw_broken_promise(exc_msg);
    return micron::move(storage.value);
  }

  bool
  is_ready() const noexcept
  {
    return __rdy.get(memory_order_acquire) == 1;
  }

  bool
  valid() const noexcept
  {
    return true;
  }
};

// void
template<> class futex_shared_state<void>
{
  mutable micron::atomic_token<u32> __rdy{ 0 };
  micron::atomic_token<usize> refs;
  bool has_exception;
  __futex_claims claims;
  __future_message exc_msg;

  __futex_waiters waiters;

public:
  futex_shared_state() : refs(1), has_exception(false) { }

  futex_shared_state(const futex_shared_state &) = delete;
  futex_shared_state &operator=(const futex_shared_state &) = delete;

  void
  __take_future()
  {
    if ( !claims.take(__futex_claims::future) ) exc<except::future_error>("future already retrieved");
    __acquire();
  }

  void
  __acquire() noexcept
  {
    refs.fetch_add(1, memory_order::relaxed);
  }

  bool
  __release() noexcept
  {
    return refs.sub_fetch(1, memory_order::acq_rel) == 0;
  }

  void
  wait() const
  {
    while ( __rdy.get(memory_order_acquire) == 0 ) micron::wait_futex(__rdy.ptr(), 0u);
  }

  future_status
  wait_for(fduration_t __ms) const
  {
    return __futex_wait_for(__rdy, __ms);
  }

  void
  set_value()
  {
    if ( !claims.take(__futex_claims::producer) ) exc<except::future_error>("promise already satisfied");
    has_exception = false;
    micron::release_futex(__rdy.ptr(), 1u, 0x7fffffffu);
    waiters.wake();
  }

  bool
  __try_set_exception(const char *msg) noexcept
  {
    if ( !claims.take(__futex_claims::producer) ) return false;
    exc_msg.assign(msg);
    has_exception = true;
    micron::release_futex(__rdy.ptr(), 1u, 0x7fffffffu);
    waiters.wake();
    return true;
  }

  void
  set_exception(const char *msg) noexcept
  {
    (void)__try_set_exception(msg);
  }

  bool
  __arm_waiter(usize __tok, void (*__res)(usize)) noexcept
  {
    return waiters.arm(__tok, __res);
  }

  void
  __disarm_waiter(usize __tok, void (*__res)(usize)) noexcept
  {
    waiters.disarm(__tok, __res);
  }

  void
  get()
  {
    wait();
    if ( !claims.take(__futex_claims::consumer) ) exc<except::future_error>("future already retrieved");
    if ( has_exception ) __throw_broken_promise(exc_msg);
  }

  bool
  is_ready() const noexcept
  {
    return __rdy.get(memory_order_acquire) == 1;
  }

  bool
  valid() const noexcept
  {
    return true;
  }
};

template<class T>
class [[nodiscard("a dropped micron::futex_future discards the result and broken-promise "
                  "detection")]] futex_future
{
  futex_shared_state<T> *state = nullptr;
  friend class futex_promise<T>;

  explicit futex_future(futex_shared_state<T> *__s) noexcept : state(__s) { }

public:
  futex_future() noexcept = default;
  futex_future(const futex_future &) = delete;
  futex_future &operator=(const futex_future &) = delete;

  futex_future(futex_future &&__o) noexcept : state(__o.state) { __o.state = nullptr; }

  futex_future &
  operator=(futex_future &&__o) noexcept
  {
    if ( this != &__o ) {
      if ( state && state->__release() ) delete state;
      state = __o.state;
      __o.state = nullptr;
    }
    return *this;
  }

  ~futex_future()
  {
    if ( state && state->__release() ) delete state;
  }

  // internal: the shared state (for the coroutine co_await adapter in the engine layer)
  futex_shared_state<T> *
  __shared() const noexcept
  {
    return state;
  }

  T
  get()
  {
    if ( !state ) [[unlikely]]
      exc<except::future_error>("micron::futex_future: get() on a future with no shared state");
    return state->get();
  }

  bool
  valid() const noexcept
  {
    return state != nullptr;
  }

  void
  wait() const
  {
    if ( !state ) [[unlikely]]
      exc<except::future_error>("micron::futex_future: wait() on a future with no shared state");
    state->wait();
  }

  future_status
  wait_for(fduration_t __t) const
  {
    if ( !state ) [[unlikely]]
      exc<except::future_error>("micron::futex_future: wait_for() on a future with no shared state");
    return state->wait_for(__t);
  }
};

template<> class [[nodiscard("a dropped micron::futex_future discards broken-promise detection")]] futex_future<void>
{
  futex_shared_state<void> *state = nullptr;
  friend class futex_promise<void>;

  explicit futex_future(futex_shared_state<void> *__s) noexcept : state(__s) { }

public:
  futex_future() noexcept = default;
  futex_future(const futex_future &) = delete;
  futex_future &operator=(const futex_future &) = delete;

  futex_future(futex_future &&__o) noexcept : state(__o.state) { __o.state = nullptr; }

  futex_future &
  operator=(futex_future &&__o) noexcept
  {
    if ( this != &__o ) {
      if ( state && state->__release() ) delete state;
      state = __o.state;
      __o.state = nullptr;
    }
    return *this;
  }

  ~futex_future()
  {
    if ( state && state->__release() ) delete state;
  }

  futex_shared_state<void> *
  __shared() const noexcept
  {
    return state;
  }

  void
  get()
  {
    if ( !state ) [[unlikely]]
      exc<except::future_error>("micron::futex_future: get() on a future with no shared state");
    state->get();
  }

  bool
  valid() const noexcept
  {
    return state != nullptr;
  }

  void
  wait() const
  {
    if ( !state ) [[unlikely]]
      exc<except::future_error>("micron::futex_future: wait() on a future with no shared state");
    state->wait();
  }

  future_status
  wait_for(fduration_t __t) const
  {
    if ( !state ) [[unlikely]]
      exc<except::future_error>("micron::futex_future: wait_for() on a future with no shared state");
    return state->wait_for(__t);
  }
};

template<class T> class futex_promise
{
  futex_shared_state<T> *state;

public:
  futex_promise() : state(new futex_shared_state<T>()) { }

  futex_promise(const futex_promise &) = delete;
  futex_promise &operator=(const futex_promise &) = delete;

  futex_promise(futex_promise &&__o) noexcept : state(__o.state) { __o.state = nullptr; }

  futex_promise &
  operator=(futex_promise &&__o) noexcept
  {
    if ( this != &__o ) {
      __abandon();
      state = __o.state;
      __o.state = nullptr;
    }
    return *this;
  }

  ~futex_promise() { __abandon(); }

  futex_future<T>
  get_future()
  {
    __state().__take_future();
    return futex_future<T>{ state };
  }

  void
  set_value(const T &__v)
  {
    __state().set_value(__v);
  }

  void
  set_value(T &&__v)
  {
    __state().set_value(micron::move(__v));
  }

  void
  set_exception(const char *__msg = "user exception")
  {
    if ( !__state().__try_set_exception(__msg) ) exc<except::future_error>("promise already satisfied");
  }

private:
  futex_shared_state<T> &
  __state() const
  {
    if ( !state ) exc<except::future_error>("promise has no state");
    return *state;
  }

  void
  __abandon() noexcept
  {
    if ( state ) {
      if ( !state->is_ready() ) state->set_exception(nullptr);
      if ( state->__release() ) delete state;
      state = nullptr;
    }
  }
};

template<> class futex_promise<void>
{
  futex_shared_state<void> *state;

public:
  futex_promise() : state(new futex_shared_state<void>()) { }

  futex_promise(const futex_promise &) = delete;
  futex_promise &operator=(const futex_promise &) = delete;

  futex_promise(futex_promise &&__o) noexcept : state(__o.state) { __o.state = nullptr; }

  futex_promise &
  operator=(futex_promise &&__o) noexcept
  {
    if ( this != &__o ) {
      __abandon();
      state = __o.state;
      __o.state = nullptr;
    }
    return *this;
  }

  ~futex_promise() { __abandon(); }

  futex_future<void>
  get_future()
  {
    __state().__take_future();
    return futex_future<void>{ state };
  }

  void
  set_value()
  {
    __state().set_value();
  }

  void
  set_exception(const char *__msg = "user exception")
  {
    if ( !__state().__try_set_exception(__msg) ) exc<except::future_error>("promise already satisfied");
  }

private:
  futex_shared_state<void> &
  __state() const
  {
    if ( !state ) exc<except::future_error>("promise has no state");
    return *state;
  }

  void
  __abandon() noexcept
  {
    if ( state ) {
      if ( !state->is_ready() ) state->set_exception(nullptr);
      if ( state->__release() ) delete state;
      state = nullptr;
    }
  }
};

}      // namespace micron
