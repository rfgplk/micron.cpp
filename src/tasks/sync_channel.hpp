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
#include "../sync/futex.hpp"
#include "../types.hpp"

#include "__channel.hpp"

namespace micron
{

class __channel_permits
{
  static constexpr u32 __sealed = 0x80000000u;
  atomic_token<u32> __count;
  atomic_token<u32> __waiters{ 0 };

public:
  explicit __channel_permits(u32 __n) noexcept : __count(__n) { }

  bool
  try_wait() noexcept
  {
    u32 __n = __count.get(memory_order_acquire);
    while ( __n & ~__sealed ) {
      if ( __count.compare_exchange_weak(__n, __n - 1, memory_order_acquire, memory_order_relaxed) ) return true;
    }
    return false;
  }

  bool
  wait() noexcept
  {
    if ( try_wait() ) return true;
    // NOTE: pair waiter registration and the count recheck with the posting thread
    __waiters.fetch_add(1, memory_order_seq_cst);
    bool __got;
    for ( ;; ) {
      const u32 __n = __count.get(memory_order_seq_cst);
      if ( (__got = try_wait()) || __n == __sealed ) break;
      if ( !__n ) (void)try_wait_futex(__count.ptr(), 0);
    }
    __waiters.fetch_sub(1, memory_order_relaxed);
    return __got;
  }

  void
  flag() noexcept
  {
    __count.fetch_add(1, memory_order_seq_cst);
    if ( __waiters.get(memory_order_seq_cst) ) wake_futex(__count.ptr());
  }

  void
  close() noexcept
  {
    if ( !(__count.fetch_or(__sealed, memory_order_seq_cst) & __sealed) ) wake_futex(__count.ptr(), 0x7fffffff);
  }
};

template<class T, usize Cap = 256> class sync_channel
{
  static_assert(Cap < 0x80000000u, "sync_channel capacity exceeds its permit counter");
  micron::crossbeam<T, Cap> __ring;
  __channel_permits __space{ static_cast<u32>(Cap) };
  __channel_permits __items{ 0 };
  __channel_writers __writers;

  bool
  __publish(T &&__v) noexcept
  {
    if ( !__writers.enter() ) return false;
    while ( !__ring.push(micron::move(__v)) ) __cpu_pause();
    __items.flag();
    if ( __writers.leave() ) __items.close();
    return true;
  }

  bool
  __consume(T &__out) noexcept
  {
    while ( !__ring.pop(__out) ) __cpu_pause();
    __space.flag();
    return true;
  }

public:
  sync_channel() = default;
  sync_channel(const sync_channel &) = delete;
  sync_channel &operator=(const sync_channel &) = delete;

  bool
  push(T __v) noexcept
  {
    if ( is_closed() || !__space.wait() ) return false;
    return __publish(micron::move(__v));
  }

  bool
  pull(T &__out) noexcept
  {
    return __items.wait() && __consume(__out);
  }

  bool
  try_push(T __v) noexcept
  {
    if ( is_closed() || !__space.try_wait() ) return false;
    return __publish(micron::move(__v));
  }

  bool
  try_pull(T &__out) noexcept
  {
    return __items.try_wait() && __consume(__out);
  }

  void
  close() noexcept
  {
    if ( __writers.close() ) __items.close();
    __space.close();
  }

  bool
  is_closed() const noexcept
  {
    return __writers.is_closed();
  }
};

};      // namespace micron
