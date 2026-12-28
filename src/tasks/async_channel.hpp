//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits/__abc_mt.hpp"      // autofires MICRON_ABC_MT; must precede abcmalloc

#include "../atomic/atomic.hpp"
#include "../bits/__pause.hpp"
#include "../queue/crossbeam.hpp"
#include "../types.hpp"

#include "__channel.hpp"
#include "async_sync.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// a bounded, coroutine-awaitable MPMC channel

namespace micron
{

enum class chan_status : u8 { ok = 0, empty = 1, closed = 2 };

template<class T> struct chan_pull {
  bool ok;
  T value;
};

template<class T, usize Cap = 256> class async_channel
{
  micron::crossbeam<T, Cap> __ring;
  micron::coro::async_semaphore __space{ static_cast<i64>(Cap) };      // free slots (<= ring capacity)
  micron::coro::async_semaphore __items{ 0 };                          // available items
  __channel_writers __writers;

  static i64
  __request(usize __n) noexcept
  {
    return static_cast<i64>(__n < Cap ? __n : Cap);
  }

  template<class Source>
  bool
  __publish(i64 __count, Source __source)
  {
    if ( !__writers.enter() ) return false;
    i64 __done = 0;
#if !defined(__micron_freestanding) || defined(__micron_eh)
    try {
#endif
      for ( ; __done < __count; ++__done )
        while ( !__ring.push(__source(__done)) ) __cpu_pause();
#if !defined(__micron_freestanding) || defined(__micron_eh)
    } catch ( ... ) {
      // NOTE: a failed construction consumes a ring position until a reader skips it
      close();
      __items.release(__done);
      if ( __writers.leave() ) __items.__seal(true);
      throw;
    }
#endif
    __items.release(__done);
    if ( __writers.leave() ) __items.__seal(true);
    return true;
  }

  void
  __consume(T *__dst, i64 __count)
  {
    i64 __done = 0;
#if !defined(__micron_freestanding) || defined(__micron_eh)
    try {
#endif
      for ( ; __done < __count; ++__done )
        while ( !__ring.pop(__dst[__done]) ) __cpu_pause();
#if !defined(__micron_freestanding) || defined(__micron_eh)
    } catch ( ... ) {
      __space.release(__done + 1);
      __items.__refund(__count - __done - 1);
      throw;
    }
#endif
    __space.release(__count);
  }

public:
  async_channel() = default;
  async_channel(const async_channel &) = delete;
  async_channel &operator=(const async_channel &) = delete;

  micron::task<bool>
  push(T __v)
  {
    if ( !(co_await __space.acquire()) ) co_return false;
    co_return __publish(1, [&__v](i64) -> T && { return micron::move(__v); });
  }

  micron::task<chan_pull<T>>
  pull()
  {
    T __v{};
    if ( !(co_await __items.acquire()) ) co_return chan_pull<T>{ false, T{} };
    __consume(__builtin_addressof(__v), 1);
    co_return chan_pull<T>{ true, micron::move(__v) };
  }

  micron::task<usize>
  push_bulk(const T *__src, usize __n)
  {
    usize __done = 0;
    while ( __done < __n ) {
      i64 __got = __space.try_acquire_many(__request(__n - __done));
      if ( !__got ) {
        if ( !(co_await __space.acquire()) ) break;
        __got = 1;
      }
      if ( !__publish(__got, [__p = __src + __done](i64 __i) -> const T & { return __p[__i]; }) ) break;
      __done += static_cast<usize>(__got);
    }
    co_return __done;
  }

  micron::task<usize>
  pull_bulk(T *__dst, usize __n)
  {
    usize __done = 0;
    while ( __done < __n ) {
      i64 __got = __items.try_acquire_many(__request(__n - __done));
      if ( !__got ) {
        if ( !(co_await __items.acquire()) ) break;
        __got = 1;
      }
      __consume(__dst + __done, __got);
      __done += static_cast<usize>(__got);
    }
    co_return __done;
  }

  bool
  post(T __v) noexcept
  {
    if ( !__space.try_acquire() ) return false;
    return __publish(1, [&__v](i64) -> T && { return micron::move(__v); });
  }

  chan_status
  try_pull(T &__out) noexcept
  {
    if ( !__items.try_acquire() ) {
      if ( !__items.__sealed() ) return chan_status::empty;
      if ( !__items.try_acquire() ) return chan_status::closed;
    }
    __consume(__builtin_addressof(__out), 1);
    return chan_status::ok;
  }

  void
  close() noexcept
  {
    const bool __done = __writers.close();
    __space.abort();
    if ( __done ) __items.__seal(true);
  }

  bool
  is_closed() const noexcept
  {
    return __writers.is_closed();
  }
};

};      // namespace micron
