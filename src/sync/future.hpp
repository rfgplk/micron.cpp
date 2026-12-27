//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../atomic/atomic.hpp"
#include "../chrono/clock.hpp"
#include "../memory/actions.hpp"
#include "../memory/placement_new.hpp"
#include "../mutex/locks.hpp"
#include "../mutex/mutex.hpp"

namespace micron
{

enum class future_errc { broken_promise = 1, future_already_retrieved, promise_already_satisfied, no_state };

enum class future_status { ready, timeout, deferred };

enum class launch { async = 1, deferred = 2 };

class broken_promise
{
  const char *__msg;

public:
  broken_promise() noexcept : __msg("broken promise") { }

  explicit broken_promise(const char *m) noexcept : __msg(m ? m : "broken promise") { }

  const char *
  what() const noexcept
  {
    return __msg;
  }
};

// A producer may supply a stack buffer. Transfer its copy into the exception
// before unwinding can destroy the last owner of the shared state.
struct __future_message {
  char *text = nullptr;

  __future_message() noexcept = default;
  __future_message(const __future_message &) = delete;
  __future_message &operator=(const __future_message &) = delete;

  __future_message(__future_message &&other) noexcept : text(other.text) { other.text = nullptr; }

  ~__future_message() { delete[] text; }

  void
  assign(const char *msg) noexcept
  {
    if ( !msg ) return;
    usize n = 0;
    while ( msg[n] ) ++n;
#if defined(__micron_exceptions)
    try {
      text = new char[n + 1];
    } catch ( ... ) {
      return;
    }
#else
    text = new char[n + 1];
#endif
    for ( usize i = 0; i <= n; ++i ) text[i] = msg[i];
  }
};

struct __owned_broken_promise: broken_promise {
  __future_message message;

  explicit __owned_broken_promise(__future_message &&msg) noexcept : broken_promise(msg.text), message(micron::move(msg)) { }
};

[[noreturn]] inline void
__throw_broken_promise(__future_message &msg)
{
#if defined(__micron_exceptions)
  if ( msg.text ) throw __owned_broken_promise(micron::move(msg));
  throw broken_promise{};
#else
  micron::exc<except::future_error>(msg.text ? msg.text : "broken promise");
#endif
}

// Reserve construction before calling user code. Waiting on the same future
// with a zero timeout from a value constructor must observe a pending result.
class __future_publication
{
  enum : u8 { pending, writing, ready };

  atomic_token<u8> status{ pending };

public:
  bool
  reserve() noexcept
  {
    u8 expected = pending;
    return status.compare_exchange_strong(expected, writing, memory_order::acquire);
  }

  void
  retry() noexcept
  {
    status.store(pending, memory_order::release);
  }

  void
  publish() noexcept
  {
    status.store(ready, memory_order::release);
  }

  bool
  is_ready() const noexcept
  {
    return status.get(memory_order::acquire) == ready;
  }

  future_status
  wait_for(fduration_t ms) const
  {
    if ( is_ready() ) return future_status::ready;
    if ( !(ms > 0) ) return future_status::timeout;
    const auto start = micron::steady_clock::now();
    while ( !is_ready() ) {
      if ( micron::steady_clock::now() - start >= ms ) return future_status::timeout;
      __cpu_pause();
    }
    return future_status::ready;
  }
};

template<typename T> class shared_state
{
  mutable mutex mtx;
  atomic_token<usize> refs;
  __future_publication publication;
  bool retrieved;
  bool has_exception;
  __future_message exc_msg;

  union storage_t {
    char dummy;
    T value;

    storage_t() : dummy(0) { }

    ~storage_t() { }
  } storage;

public:
  shared_state() : refs(1), retrieved(false), has_exception(false) { }

  ~shared_state()
  {
    if ( publication.is_ready() && !has_exception ) {
      storage.value.~T();
    }
  }

  shared_state(const shared_state &) = delete;
  shared_state &operator=(const shared_state &) = delete;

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
    while ( !publication.is_ready() ) __cpu_pause();
  }

  future_status
  wait_for(fduration_t timeout) const
  {
    return publication.wait_for(timeout);
  }

  future_status
  wait_until()
  {
    wait();
    return future_status::ready;
  }

  template<typename... Args>
  void
  set_value(Args &&...args)
  {
    if ( !publication.reserve() ) exc<except::future_error>("promise already satisfied");
#if defined(__micron_exceptions)
    try {
      ::new (static_cast<void *>(__builtin_addressof(storage.value))) T(micron::forward<Args>(args)...);
    } catch ( ... ) {
      publication.retry();
      throw;
    }
#else
    ::new (static_cast<void *>(__builtin_addressof(storage.value))) T(micron::forward<Args>(args)...);
#endif
    publication.publish();
  }

  bool
  __try_set_exception(const char *msg) noexcept
  {
    if ( !publication.reserve() ) return false;
    exc_msg.assign(msg);
    has_exception = true;
    publication.publish();
    return true;
  }

  void
  set_exception(const char *msg) noexcept
  {
    (void)__try_set_exception(msg);
  }

  T
  get()
  {
    wait();

    {
      lock_guard<mutex> lck(mtx);
      if ( retrieved ) exc<except::future_error>("future already retrieved");
      retrieved = true;
    }

    if ( has_exception ) __throw_broken_promise(exc_msg);

    return micron::move(storage.value);
  }

  bool
  is_ready() const
  {
    return publication.is_ready();
  }

  bool
  valid() const
  {
    return true;
  }
};

template<> class shared_state<void>
{
  mutable mutex mtx;
  atomic_token<usize> refs;
  __future_publication publication;
  bool retrieved;
  bool has_exception;
  __future_message exc_msg;

public:
  shared_state() : refs(1), retrieved(false), has_exception(false) { }

  shared_state(const shared_state &) = delete;
  shared_state &operator=(const shared_state &) = delete;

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
    while ( !publication.is_ready() ) __cpu_pause();
  }

  future_status
  wait_for(fduration_t timeout) const
  {
    return publication.wait_for(timeout);
  }

  future_status
  wait_until()
  {
    wait();
    return future_status::ready;
  }

  void
  set_value()
  {
    if ( !publication.reserve() ) exc<except::future_error>("promise already satisfied");
    publication.publish();
  }

  bool
  __try_set_exception(const char *msg) noexcept
  {
    if ( !publication.reserve() ) return false;
    exc_msg.assign(msg);
    has_exception = true;
    publication.publish();
    return true;
  }

  void
  set_exception(const char *msg) noexcept
  {
    (void)__try_set_exception(msg);
  }

  void
  get()
  {
    wait();

    {
      lock_guard<mutex> lck(mtx);
      if ( retrieved ) exc<except::future_error>("future already retrieved");
      retrieved = true;
    }
    if ( has_exception ) __throw_broken_promise(exc_msg);
  }

  bool
  is_ready() const
  {
    return publication.is_ready();
  }

  bool
  valid() const
  {
    return true;
  }
};

template<typename T> class shared_state<T &>
{
  mutable mutex mtx;
  atomic_token<usize> refs;
  __future_publication publication;
  bool retrieved;
  bool has_exception;
  __future_message exc_msg;
  T *ptr;

public:
  shared_state() : refs(1), retrieved(false), has_exception(false), ptr(nullptr) { }

  shared_state(const shared_state &) = delete;
  shared_state &operator=(const shared_state &) = delete;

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
    while ( !publication.is_ready() ) __cpu_pause();
  }

  future_status
  wait_for(fduration_t timeout) const
  {
    return publication.wait_for(timeout);
  }

  future_status
  wait_until()
  {
    wait();
    return future_status::ready;
  }

  void
  set_value(T &ref)
  {
    if ( !publication.reserve() ) exc<except::future_error>("promise already satisfied");
    ptr = __builtin_addressof(ref);
    publication.publish();
  }

  bool
  __try_set_exception(const char *msg) noexcept
  {
    if ( !publication.reserve() ) return false;
    exc_msg.assign(msg);
    has_exception = true;
    publication.publish();
    return true;
  }

  void
  set_exception(const char *msg) noexcept
  {
    (void)__try_set_exception(msg);
  }

  T &
  get()
  {
    wait();

    {
      lock_guard<mutex> lck(mtx);
      if ( retrieved ) exc<except::future_error>("future already retrieved");
      retrieved = true;
    }
    if ( has_exception ) __throw_broken_promise(exc_msg);

    return *ptr;
  }

  bool
  is_ready() const
  {
    return publication.is_ready();
  }

  bool
  valid() const
  {
    return true;
  }
};

template<typename T> class promise;
template<typename T> class future;

template<typename T> class future
{
  shared_state<T> *state;

  template<typename U> friend class promise;

  explicit future(shared_state<T> *s) : state(s) { }

public:
  future() noexcept : state(nullptr) { }

  future(const future &) = delete;
  future &operator=(const future &) = delete;

  future(future &&other) noexcept : state(other.state) { other.state = nullptr; }

  future &
  operator=(future &&other) noexcept
  {
    if ( this != &other ) {
      if ( state && state->__release() ) {
        delete state;
      }
      state = other.state;
      other.state = nullptr;
    }
    return *this;
  }

  ~future()
  {
    if ( state && state->__release() ) {
      delete state;
    }
  }

  T
  get()
  {
    if ( !state ) {
      exc<except::future_error>("");
    }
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
    if ( !state ) {
      exc<except::future_error>("");
    }
    state->wait();
  }

  future_status
  wait_for(fduration_t timeout_duration) const
  {
    if ( !state ) {
      exc<except::future_error>("");
    }
    return state->wait_for(timeout_duration);
  }

  future_status
  wait_until()
  {
    wait();
    return future_status::ready;
  }
};

template<> class future<void>
{
  shared_state<void> *state;

  template<typename U> friend class promise;

  explicit future(shared_state<void> *s) : state(s) { }

public:
  future() noexcept : state(nullptr) { }

  future(const future &) = delete;
  future &operator=(const future &) = delete;

  future(future &&other) noexcept : state(other.state) { other.state = nullptr; }

  future &
  operator=(future &&other) noexcept
  {
    if ( this != &other ) {
      if ( state && state->__release() ) {
        delete state;
      }
      state = other.state;
      other.state = nullptr;
    }
    return *this;
  }

  ~future()
  {
    if ( state && state->__release() ) {
      delete state;
    }
  }

  void
  get()
  {
    if ( !state ) {
      exc<except::future_error>("");
    }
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
    if ( !state ) {
      exc<except::future_error>("");
    }
    state->wait();
  }

  future_status
  wait_for(fduration_t timeout_duration) const
  {
    if ( !state ) {
      exc<except::future_error>("");
    }
    return state->wait_for(timeout_duration);
  }

  future_status
  wait_until()
  {
    wait();
    return future_status::ready;
  }
};

template<typename T> class future<T &>
{
  shared_state<T &> *state;

  template<typename U> friend class promise;

  explicit future(shared_state<T &> *s) : state(s) { }

public:
  future() noexcept : state(nullptr) { }

  future(const future &) = delete;
  future &operator=(const future &) = delete;

  future(future &&other) noexcept : state(other.state) { other.state = nullptr; }

  future &
  operator=(future &&other) noexcept
  {
    if ( this != &other ) {
      if ( state && state->__release() ) {
        delete state;
      }
      state = other.state;
      other.state = nullptr;
    }
    return *this;
  }

  ~future()
  {
    if ( state && state->__release() ) {
      delete state;
    }
  }

  T &
  get()
  {
    if ( !state ) {
      exc<except::future_error>("");
    }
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
    if ( !state ) {
      exc<except::future_error>("");
    }
    state->wait();
  }

  future_status
  wait_for(fduration_t timeout_duration) const
  {
    if ( !state ) {
      exc<except::future_error>("");
    }
    return state->wait_for(timeout_duration);
  }

  future_status
  wait_until()
  {
    wait();
    return future_status::ready;
  }
};

};      // namespace micron
