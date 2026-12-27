//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../src/io/console.hpp"
#include "../src/linux/sys/time.hpp"
#include "../src/math/reduce.hpp"

namespace math_bench
{
constexpr usize n = 256;
inline volatile f64 sink;

inline u64
now()
{
  micron::timespec_t t{};
  micron::clock_gettime(micron::clock_thread_cputime_id, t);
  return u64(t.tv_sec) * 1000000000 + u64(t.tv_nsec);
}

template<class Fn>
void
measure(const char *label, usize calls, Fn fn)
{
  u64 samples[7]{};
  for ( usize run = 0; run < 11; ++run ) {
    f64 check = 0;
    const auto start = now();
    for ( usize j = 0; j < calls; ++j ) {
      asm volatile("" ::: "memory");
      check += fn(j % n);
    }
    const auto elapsed = now() - start;
    if ( !micron::math::ieee::is_finite(check) ) __builtin_trap();
    sink = check;
    if ( run >= 4 ) samples[run - 4] = elapsed;
  }
  micron::io::println(label, "  ", micron::math::median(samples, samples + 7) * 1000 / calls, " ps/call");
}
}      // namespace math_bench
