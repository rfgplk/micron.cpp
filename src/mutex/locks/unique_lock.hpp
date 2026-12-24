//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../locks.hpp"
#include "__guard.hpp"

#include "../../atomic/atomic.hpp"
#include "../../sync/yield.hpp"

#include "../../concepts.hpp"

namespace micron
{
template<lock_starts S, is_mutex M = mutex> class unique_lock
{
  M *mtx;
  void (M::*rptr)();

  void
  __verify()
  {
    if ( !mtx ) exc<except::library_error>("micron::unique_lock lock() no mtx");
  }

public:
  ~unique_lock()
  {
    if ( mtx && rptr ) __impl::__guard_release(*mtx, rptr);
  }

  unique_lock(M *m)
    requires(S == lock_starts::locked)
      : mtx(m), rptr((*m)()) { };
  unique_lock(M *m)
    requires(S == lock_starts::adopt)
      : mtx(m), rptr(m->retrieve()) { };
  unique_lock(M *m)
    requires(S == lock_starts::unlocked)
      : mtx(m), rptr(nullptr) { };
  unique_lock(M *m)
    requires(S == lock_starts::defer)
      : mtx(m), rptr(nullptr) { };
  unique_lock(M &m)
    requires(S == lock_starts::locked)
      : mtx(&m), rptr(m()) { };
  unique_lock(M &m)
    requires(S == lock_starts::adopt)
      : mtx(&m), rptr(m.retrieve()) { };
  unique_lock(M &m)
    requires(S == lock_starts::unlocked)
      : mtx(&m), rptr(nullptr) { };
  unique_lock(M &m)
    requires(S == lock_starts::defer)
      : mtx(&m), rptr(nullptr) { };

  unique_lock(M *m)
    requires(S == lock_starts::attempt)
      : mtx(m), rptr(m->try_lock() ? m->retrieve() : nullptr) { };
  unique_lock(M &m)
    requires(S == lock_starts::attempt)
      : mtx(&m), rptr(m.try_lock() ? m.retrieve() : nullptr) { };

  unique_lock(const unique_lock &) = delete;

  unique_lock(unique_lock &&o) : mtx(o.mtx), rptr(o.rptr)
  {
    o.mtx = nullptr;
    o.rptr = nullptr;
  }

  unique_lock &operator=(const unique_lock &) = delete;

  unique_lock &
  operator=(unique_lock &&o)
  {
    if ( this == &o ) return *this;                              // self-move must not discard our own lock
    if ( rptr && mtx ) __impl::__guard_release(*mtx, rptr);      // release the lock we currently hold before taking over o's
    mtx = o.mtx;
    rptr = o.rptr;
    o.mtx = nullptr;
    o.rptr = nullptr;
    return *this;
  }

  void
  lock()
  {
    __verify();
    if ( rptr ) return;              // already owns; re-locking a non-recursive mutex would self-deadlock and leak the handle
    rptr = (*mtx).operator()();      // like this so it's explicit
  }

  bool
  try_lock()
  {
    __verify();
    if ( rptr ) return false;      // already owns
    if ( (*mtx).try_lock() ) {
      rptr = (*mtx).retrieve();
      return true;
    }
    return false;
  }

  void
  unlock()
  {
    __verify();
    if ( rptr ) __impl::__guard_release(*mtx, rptr);
    rptr = nullptr;
  }

  [[nodiscard]] bool
  owns_lock() const noexcept
  {
    return rptr != nullptr;
  }

  explicit
  operator bool() const noexcept
  {
    return rptr != nullptr;
  }

  auto
  release() -> M *
  {
    __verify();
    M *t = mtx;
    mtx = nullptr;
    rptr = nullptr;
    return t;
  }

  void
  swap(unique_lock &o)
  {
    auto tm = mtx;
    auto tp = rptr;
    mtx = o.mtx;
    rptr = o.rptr;
    o.mtx = tm;
    o.rptr = tp;
  }
};

};      // namespace micron
