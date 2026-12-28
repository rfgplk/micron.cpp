//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits/__abc_mt.hpp"

#include "../atomic/atomic.hpp"

namespace micron
{

// NOTE: close excludes new writers but only the last publisher may end the stream
class __channel_writers
{
  static constexpr u32 __closed = 0x80000000u;
  atomic_token<u32> __state{ 0 };

public:
  bool
  enter() noexcept
  {
    u32 __old = __state.get(memory_order_relaxed);
    while ( __old < __closed - 1 ) {
      if ( __state.compare_exchange_weak(__old, __old + 1, memory_order_acq_rel, memory_order_relaxed) ) return true;
    }
    return false;
  }

  bool
  leave() noexcept
  {
    return __state.sub_fetch(1, memory_order_acq_rel) == __closed;
  }

  bool
  close() noexcept
  {
    return __state.fetch_or(__closed, memory_order_acq_rel) == 0;
  }

  bool
  is_closed() const noexcept
  {
    return (__state.get(memory_order_acquire) & __closed) != 0;
  }
};

}
