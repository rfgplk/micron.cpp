//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/wasm/time.hpp"

namespace micron::port
{
using micron::clock_getres;
using micron::clock_gettime;
using micron::clock_nanosleep;
using micron::nanosleep;

constexpr i64 ticks_per_sec_v = 1'000'000'000;

constexpr i64
ticks_per_sec() noexcept
{
  return ticks_per_sec_v;
}

inline i64
mono_ticks() noexcept
{
  return __micron_wasm_host_clock(1);
}

inline i64
real_ticks() noexcept
{
  return __micron_wasm_host_clock(0);
}

inline time64_t
wall_seconds() noexcept
{
  return micron::time();
}

inline clock_t
cpu_clock() noexcept
{
  return -1;
}

inline ssize_t
clock_settime(clockid_t, const timespec_t &) noexcept
{
  return -95;
}

inline void
sleep_ns(i64 ns) noexcept
{
  if ( ns > 0 ) (void)nanosleep(timespec_t{ ns / ticks_per_sec_v, ns % ticks_per_sec_v });
}
}      // namespace micron::port
