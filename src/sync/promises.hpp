//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../mutex/locks.hpp"
#include "../mutex/mutex.hpp"

#include "future.hpp"

namespace micron
{
// broken_promise is now defined in future.hpp
template<typename T> class promise
{
  shared_state<T> *state;
  atomic_token<bool> future_retrieved;

public:
  promise() : state(new shared_state<T>()), future_retrieved(false) { }

  promise(const promise &) = delete;
  promise &operator=(const promise &) = delete;

  promise(promise &&other) noexcept : state(other.state), future_retrieved(other.future_retrieved.get(memory_order::relaxed))
  {
    other.state = nullptr;
    other.future_retrieved = false;
  }

  promise &
  operator=(promise &&other) noexcept
  {
    if ( this != &other ) {
      if ( state ) {
        if ( future_retrieved.get(memory_order::relaxed) && !state->is_ready() ) {
          state->set_exception(nullptr);
        }
        if ( state->__release() ) delete state;
      }
      state = other.state;
      future_retrieved = other.future_retrieved.get(memory_order::relaxed);
      other.state = nullptr;
      other.future_retrieved = false;
    }
    return *this;
  }

  ~promise()
  {
    if ( state ) {
      if ( future_retrieved.get(memory_order::relaxed) && !state->is_ready() ) {
        state->set_exception(nullptr);
      }
      if ( state->__release() ) delete state;
    }
  }

  future<T>
  get_future()
  {
    if ( !state ) {
      exc<except::future_error>("promise has no state");
    }
    if ( future_retrieved.swap(true, memory_order::relaxed) ) exc<except::future_error>("future already retrieved");
    state->__acquire();      // the future gets its own strong ref to the shared state
    return future<T>(state);
  }

  void
  set_value(const T &value)
  {
    if ( !state ) {
      exc<except::future_error>("promise has no state");
    }
    state->set_value(value);
  }

  void
  set_value(T &&value)
  {
    if ( !state ) {
      exc<except::future_error>("promise has no state");
    }
    state->set_value(micron::move(value));
  }

  void
  set_exception(const char *msg = "user exception")
  {
    if ( !state ) {
      exc<except::future_error>("promise has no state");
    }
    if ( !state->__try_set_exception(msg) ) exc<except::future_error>("promise already satisfied");
  }

  void
  set_value_at_thread_exit(const T &value)
  {
    set_value(value);
  }

  void
  set_value_at_thread_exit(T &&value)
  {
    set_value(micron::move(value));
  }
};

template<> class promise<void>
{
  shared_state<void> *state;
  atomic_token<bool> future_retrieved;

public:
  promise() : state(new shared_state<void>()), future_retrieved(false) { }

  promise(const promise &) = delete;
  promise &operator=(const promise &) = delete;

  promise(promise &&other) noexcept : state(other.state), future_retrieved(other.future_retrieved.get(memory_order::relaxed))
  {
    other.state = nullptr;
    other.future_retrieved = false;
  }

  promise &
  operator=(promise &&other) noexcept
  {
    if ( this != &other ) {
      if ( state ) {
        if ( future_retrieved.get(memory_order::relaxed) && !state->is_ready() ) {
          state->set_exception(nullptr);
        }
        if ( state->__release() ) delete state;
      }
      state = other.state;
      future_retrieved = other.future_retrieved.get(memory_order::relaxed);
      other.state = nullptr;
      other.future_retrieved = false;
    }
    return *this;
  }

  ~promise()
  {
    if ( state ) {
      if ( future_retrieved.get(memory_order::relaxed) && !state->is_ready() ) {
        state->set_exception(nullptr);
      }
      if ( state->__release() ) delete state;
    }
  }

  future<void>
  get_future()
  {
    if ( !state ) {
      exc<except::future_error>("promise has no state");
    }
    if ( future_retrieved.swap(true, memory_order::relaxed) ) exc<except::future_error>("future already retrieved");
    state->__acquire();
    return future<void>(state);
  }

  void
  set_value()
  {
    if ( !state ) {
      exc<except::future_error>("promise has no state");
    }
    state->set_value();
  }

  void
  set_exception(const char *msg = "user exception")
  {
    if ( !state ) {
      exc<except::future_error>("promise has no state");
    }
    if ( !state->__try_set_exception(msg) ) exc<except::future_error>("promise already satisfied");
  }

  void
  set_value_at_thread_exit()
  {
    set_value();
  }
};

template<typename T> class promise<T &>
{
  shared_state<T &> *state;
  atomic_token<bool> future_retrieved;

public:
  promise() : state(new shared_state<T &>()), future_retrieved(false) { }

  promise(const promise &) = delete;
  promise &operator=(const promise &) = delete;

  promise(promise &&other) noexcept : state(other.state), future_retrieved(other.future_retrieved.get(memory_order::relaxed))
  {
    other.state = nullptr;
    other.future_retrieved = false;
  }

  promise &
  operator=(promise &&other) noexcept
  {
    if ( this != &other ) {
      if ( state ) {
        if ( future_retrieved.get(memory_order::relaxed) && !state->is_ready() ) {
          state->set_exception(nullptr);
        }
        if ( state->__release() ) delete state;
      }
      state = other.state;
      future_retrieved = other.future_retrieved.get(memory_order::relaxed);
      other.state = nullptr;
      other.future_retrieved = false;
    }
    return *this;
  }

  ~promise()
  {
    if ( state ) {
      if ( future_retrieved.get(memory_order::relaxed) && !state->is_ready() ) {
        state->set_exception(nullptr);
      }
      if ( state->__release() ) delete state;
    }
  }

  future<T &>
  get_future()
  {
    if ( !state ) {
      exc<except::future_error>("promise has no state");
    }
    if ( future_retrieved.swap(true, memory_order::relaxed) ) exc<except::future_error>("future already retrieved");
    state->__acquire();
    return future<T &>(state);
  }

  void
  set_value(T &value)
  {
    if ( !state ) {
      exc<except::future_error>("promise has no state");
    }
    state->set_value(value);
  }

  void
  set_exception(const char *msg = "user exception")
  {
    if ( !state ) {
      exc<except::future_error>("promise has no state");
    }
    if ( !state->__try_set_exception(msg) ) exc<except::future_error>("promise already satisfied");
  }

  void
  set_value_at_thread_exit(T &value)
  {
    set_value(value);
  }
};
};      // namespace micron
