//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits/__abc_mt.hpp"      // autofires MICRON_ABC_MT; must precede abcmalloc

#include "../__special/coroutine"

#include "../atomic/atomic.hpp"
#include "../queue/chase_lev.hpp"
#include "../sync/futex.hpp"
#include "../sync/yield.hpp"
#include "../types.hpp"

#include "frame.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// scheduler core
//
// outside task.hpp so the task promise final_suspend can call __child_complete without an include cycle

namespace micron
{
namespace fiber
{
struct fiber;      // fwd
};

namespace coro
{

#if !defined(MICRON_CORO_DEQUE_CAP)
#define MICRON_CORO_DEQUE_CAP 1024
#endif
inline constexpr usize __cl_deque_cap = MICRON_CORO_DEQUE_CAP;

struct alignas(64) worker {      // alignas: keep one worker's fields off its neighbors' cachelines

#if defined(MICRON_CORO_FIXED_DEQUE)
  micron::chase_lev<__frame_base *, __cl_deque_cap> deque;
#else
  micron::chase_lev_grow<__frame_base *, __cl_deque_cap> deque;      // stealable continuations (growable)
#endif
  __frame_base *ovf = nullptr;                // deque-overflow spill list
  micron::atomic_token<u32> active{ 0 };      // worker may be holding/running a continuation
  micron::fiber::fiber *hot = nullptr;        // resident dispatch fiber
  u32 id = 0;
  u32 tick = 0;      // __find cadence counter (periodic inbox poll for root fairness)
};

inline thread_local worker *__cur_worker = nullptr;

[[gnu::always_inline]] inline worker *
current_worker() noexcept
{
  return __cur_worker;
}

alignas(64) inline micron::atomic_token<u32> __cl_searchers{ 0 };      // workers in the pre-park search spin

#if defined(MICRON_CORO_GLOBAL_SIGNAL)
inline constexpr u32 __cl_max_searchers = 2;
// separate cachelines: every __notify_work read of sleepers must not contend with signal RMWs
alignas(64) inline micron::atomic_token<u32> __cl_signal{ 0 };
alignas(64) inline micron::atomic_token<u32> __cl_sleepers{ 0 };

[[gnu::always_inline]] inline void
__notify_work() noexcept
{
  if ( __cl_sleepers.get(micron::memory_order_relaxed) != 0 ) {
    __cl_signal.fetch_add(1, micron::memory_order_release);
    micron::wake_futex(__cl_signal.ptr(), 1);
  }
}
#else
struct alignas(64) __cl_parkslot {
  micron::atomic_token<u32> epoch{ 0 };
};

inline __cl_parkslot __cl_park[32];
alignas(64) inline micron::atomic_token<u32> __cl_sleeper_mask{ 0 };      // bit i: worker i parked (or committing to park)

// claim-and-wake one parked worker
template<bool Strong>
[[gnu::always_inline]] inline void
__cl_wake_one() noexcept
{
  u32 __m;
  if constexpr ( Strong )
    __m = __cl_sleeper_mask.fetch_or(0, micron::memory_order_seq_cst);
  else
    __m = __cl_sleeper_mask.get(micron::memory_order_relaxed);
  while ( __m != 0 ) {
    const u32 __i = static_cast<u32>(__builtin_ctz(__m));
    const u32 __bit = 1u << __i;
    const u32 __old = __cl_sleeper_mask.fetch_and(~__bit, micron::memory_order_acq_rel);
    if ( __old & __bit ) {      // claimed an actual sleeper
      __cl_park[__i].epoch.fetch_add(1, micron::memory_order_release);
      micron::wake_futex(__cl_park[__i].epoch.ptr(), 1);
      return;
    }
    __m = __old & ~__bit;      // raced the sleepers own clear
  }
}

[[gnu::always_inline]] inline void
__notify_work() noexcept
{
  if ( __cl_sleeper_mask.get(micron::memory_order_relaxed) != 0 ) __cl_wake_one<false>();
}
#endif

[[gnu::always_inline]] inline void
__count_take(__frame_base *fb) noexcept
{
  if ( fb->__pushed_kind ) {
    const u32 __old = fb->__joins.fetch_add(1, micron::memory_order_acq_rel);
    if ( __old == __frame_base::__joiner_bit - 1 ) [[unlikely]]
      __builtin_trap();
  }
}

[[gnu::always_inline]] inline std::coroutine_handle<>
__child_complete(__frame_base *child) noexcept
{
  __frame_base *parent = child->__parent;
  worker *w = __cur_worker;
  __frame_base *cont = (w != nullptr) ? w->deque.pop_bottom() : nullptr;
  // balanced pop
  if ( cont == parent && cont != nullptr && cont->__pushed_kind == __frame_base::__kind_fork ) return parent->__self;
  // detached
  // NOTE: completion can precede the matching take but the parent cannot join before that take
  const bool ready = parent->__joins.sub_fetch(1, micron::memory_order_acq_rel) == __frame_base::__joiner_bit;
  if ( cont != nullptr ) {
    if ( cont == parent ) return parent->__self;
    __count_take(cont);
    if ( ready ) {
      cont->__pushed_kind = __frame_base::__kind_plain;
      if ( w->deque.push_bottom(cont) ) [[likely]] {
        __notify_work();
      } else {
        // deque full
        // WARNING: __NEVER__ spin here; this thread is the only valid popper, so yielding cannot make room
        cont->__ovf_next = w->ovf;
        w->ovf = cont;
      }
      return parent->__self;
    }
    return cont->__self;
  }
  return ready ? parent->__self : std::noop_coroutine();
}

[[gnu::always_inline]] inline std::coroutine_handle<>
__join_suspend(__frame_base *self) noexcept
{
  if ( self->__joins.get(micron::memory_order_acquire) == 0 ) return self->__self;
  const u32 __pending = self->__joins.fetch_or(__frame_base::__joiner_bit, micron::memory_order_acq_rel);
  return __pending == 0 ? self->__self : std::noop_coroutine();
}

// NOTE: a retained callable has no resume handle and outlives its child
struct __fork_owner: __frame_base {
  void (*__drop)(__fork_owner *) noexcept;
};

[[gnu::always_inline]] inline void
__join_resume(__frame_base *self) noexcept
{
  self->__joins.store(0, micron::memory_order_relaxed);
  __frame_base *__c = self->__child_head;
  self->__child_head = nullptr;
  while ( __c != nullptr ) {
    __frame_base *__next = __c->__sibling;
    if ( __c->__self ) {
      __c->__self.destroy();
    } else {
      auto *__owner = static_cast<__fork_owner *>(__c);
      __owner->__drop(__owner);
    }
    __c = __next;
  }
}

};      // namespace coro
};      // namespace micron
