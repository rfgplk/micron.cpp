//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../src/string/format.hpp"
#include "_math_bench.hpp"

namespace float_bench
{
inline u64 seed = 0x98b627c54db13e23ull;

inline u64
random()
{
  seed ^= seed << 13;
  seed ^= seed >> 7;
  seed ^= seed << 17;
  return seed;
}

template<class F>
u64
bits(F v)
{
  return micron::math::ieee::to_bits(v);
}

struct suite {
  const char *filter;
  bool matched = false;

  explicit suite(const char *name) : filter(name) { micron::io::println("case,calls_per_sample,ps_per_call,checksum"); }

  template<class Fn>
  void
  measure(const char *name, usize count, usize repeats, Fn body)
  {
    if ( filter ) {
      usize i = 0;
      while ( name[i] && name[i] == filter[i] ) ++i;
      if ( name[i] || filter[i] ) return;
      repeats *= 8;
    }
    matched = true;
    u64 samples[7]{};
    u64 reference = 0;
    for ( usize run = 0; run < 9; ++run ) {
      u64 sum = 0;
      const u64 start = math_bench::now();
      for ( usize pass = 0; pass < repeats; ++pass ) {
        asm volatile("" ::: "memory");
        for ( usize i = 0; i < count; ++i ) sum += body(i);
      }
      asm volatile("" : "+r"(sum) : : "memory");
      const auto elapsed = math_bench::now() - start;
      if ( run && reference != sum ) __builtin_trap();
      reference = sum;
      if ( run >= 2 ) samples[run - 2] = elapsed;
    }
    const u64 calls = count * repeats;
    const auto median = micron::math::median(samples, samples + 7);
    micron::io::println(name, ",", calls, ",", median * 1000 / calls, ",", reference);
  }
};
}      // namespace float_bench
