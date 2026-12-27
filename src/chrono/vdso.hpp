//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once


#include "../bsd/elf/auxval.hpp"
#include "../bsd/sys/time.hpp"

namespace micron::chrono::vdso
{
inline constexpr bool supported = true;

namespace __impl
{
// FreeBSD's AT_TIMEKEEP points at a versioned page of rotating timehands.
// The two FAST clocks need no CPU-specific counter or frequency calibration.
struct bintime {
  posix::time_t sec;
  u64 frac;
};
struct hands {
  u32 algorithm, generation;
  u64 scale;
  u32 offset_count, mask;
  bintime offset, boot;
  byte machine[32];
};
struct timekeep {
  u32 version, enabled, current;
  hands slots[4];
};
static_assert(sizeof(hands) == (sizeof(long) == 4 ? 80 : 88) && __builtin_offsetof(timekeep, slots) == (sizeof(long) == 4 ? 12 : 16));

inline int
fast(clockid_t id, timespec_t *ts) noexcept
{
  if ( id == clock_monotonic_coarse || id == clock_realtime_coarse ) {
    const auto *tk = micron::getauxptr<timekeep>(at_timekeep);
    if ( tk && tk->version == 1 && __atomic_load_n(&tk->enabled, __ATOMIC_ACQUIRE) ) {
      for ( int retry = 0; retry < 4; ++retry ) {
        const auto i = __atomic_load_n(&tk->current, __ATOMIC_ACQUIRE);
        if ( i >= 4 ) continue;
        const auto &h = tk->slots[i];
        const auto seq = __atomic_load_n(&h.generation, __ATOMIC_ACQUIRE);
        auto now = h.offset;
        if ( id == clock_realtime_coarse ) {
          now.frac += h.boot.frac;
          now.sec += h.boot.sec + (now.frac < h.boot.frac);
        }
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if ( !seq || seq != __atomic_load_n(&h.generation, __ATOMIC_RELAXED)
             || i != __atomic_load_n(&tk->current, __ATOMIC_RELAXED) ) continue;
        ts->tv_sec = now.sec;
#if defined(__micron_arch_x86)
        const u64 carry = (u64(static_cast<u32>(now.frac)) * 1000000000) >> 32;
        ts->tv_nsec = static_cast<long>(((now.frac >> 32) * 1000000000 + carry) >> 32);
#else
        ts->tv_nsec = static_cast<long>((static_cast<__uint128_t>(now.frac) * 1000000000) >> 64);
#endif
        return 0;
      }
    }
  }
  return static_cast<int>(micron::clock_gettime(id, *ts));
}
}      // namespace __impl

using clock_gettime_fn = int (*)(clockid_t, timespec_t *);
struct resolved {
  clock_gettime_fn clock_gettime;
  bool tried;
};

inline bool
available() noexcept
{
  const auto *tk = micron::getauxptr<__impl::timekeep>(at_timekeep);
  return tk && tk->version == 1 && __atomic_load_n(&tk->enabled, __ATOMIC_ACQUIRE);
}

inline const resolved &
info() noexcept
{
  static constexpr resolved fast{ __impl::fast, true }, fallback{ nullptr, true };
  return available() ? fast : fallback;
}

inline ssize_t
clock_gettime(clockid_t id, timespec_t &ts) noexcept
{
  return __impl::fast(id, &ts);
}
}      // namespace micron::chrono::vdso
