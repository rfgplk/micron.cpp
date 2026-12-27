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
inline constexpr bool supported = false;

using clock_gettime_fn = int (*)(clockid_t, timespec_t *);
struct resolved {
  clock_gettime_fn clock_gettime;
  bool tried;
};

inline bool
available() noexcept
{
  return false;
}

inline const resolved &
info() noexcept
{
  static constexpr resolved fallback{ nullptr, true };
  return fallback;
}

inline ssize_t
clock_gettime(clockid_t id, timespec_t &ts) noexcept
{
  return micron::clock_gettime(id, ts);
}
}      // namespace micron::chrono::vdso
