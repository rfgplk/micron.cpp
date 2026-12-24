//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "futex.hpp"

#include "../atomic/atomic.hpp"
#include "../types.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// condition counter over a futex

namespace micron
{

class event_count
{
  micron::atomic_token<u32> __epoch{ 0 };        // bumped on every notify; waiters sleep while it == their key
  micron::atomic_token<u32> __waiters{ 0 };      // count of threads between prepare_wait and commit/cancel

public:
  event_count() noexcept = default;
  event_count(const event_count &) = delete;
  event_count &operator=(const event_count &) = delete;

  [[nodiscard]] u32
  prepare_wait() noexcept
  {
    // Order registration and the epoch snapshot against notify's increment and
    // waiter check. The two sides must not both observe the other's old word.
    __waiters.fetch_add(1, memory_order::seq_cst);
    return __epoch.get(memory_order::seq_cst);
  }

  // abandon the wait
  void
  cancel_wait() noexcept
  {
    __waiters.sub_fetch(1, memory_order::acq_rel);
  }

  void
  commit_wait(u32 __key, const timespec_t *__timeout = nullptr) noexcept
  {
    timespec_t deadline{};
    if ( __timeout && !micron::__futex_deadline(deadline, *__timeout) ) return cancel_wait();
    const int op = futex_private_flag | (__timeout ? futex_wait_bitset : futex_wait);
    while ( __epoch.get(memory_order::acquire) == __key ) {
      auto r = micron::__futex(__epoch.ptr(), op, __key, __timeout ? &deadline : nullptr, nullptr, 0xffffffffu);
      if ( r < 0 && r != -error::try_again && r != -error::interrupted ) break;
    }
    cancel_wait();
  }

  // wake one parked waiter (if any)
  void
  notify_one() noexcept
  {
    __epoch.fetch_add(1, memory_order::seq_cst);
    if ( __waiters.get(memory_order::seq_cst) != 0 ) micron::wake_futex(__epoch.ptr(), 1);
  }

  // wake all parked waiters (if any)
  void
  notify_all() noexcept
  {
    __epoch.fetch_add(1, memory_order::seq_cst);
    if ( __waiters.get(memory_order::seq_cst) != 0 ) micron::wake_futex(__epoch.ptr(), 0x7fffffff);
  }
};

};      // namespace micron
