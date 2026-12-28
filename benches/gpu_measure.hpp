//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include <micron/io/console.hpp>
#include <micron/linux/sys/time.hpp>
#include <micron/opencl.hpp>

namespace gpu_bench
{
using micron::io::println;
inline constexpr usize samples = 11;

inline u64
now_ns()
{
  micron::timespec_t time{};
  micron::clock_gettime(micron::clock_monotonic, time);
  return static_cast<u64>(time.tv_sec) * 1000000000ull + time.tv_nsec;
}

inline void
check(i32 e)
{
  if ( e ) {
    println("opencl error ", e);
    micron::sys_group_exit(2);
  }
}

struct measurement {
  u64 timings[samples]{}, first{};
  micron::gfx::compute_stats before{};

  template<class... Fields>
  void
  report(const micron::cl::device &dev, const char *name, const char *type, const Fields &...fields) const
  {
    const auto &s = dev.stats();
    static bool printed = false;
    println(printed ? "," : "", "[\"", name, "\",\"", type, "\",", fields..., ",", first, ",", timings[0], ",", timings[samples / 2], ",",
            timings[9], ",", s.dispatches - before.dispatches, ",", s.uploaded_bytes - before.uploaded_bytes, ",",
            s.downloaded_bytes - before.downloaded_bytes, ",", s.copied_bytes - before.copied_bytes, ",",
            s.filled_bytes - before.filled_bytes, ",", s.allocations - before.allocations, ",", s.blocking_calls - before.blocking_calls,
            "]");
    printed = true;
  }

  template<class Fn, class Prepare>
  void
  run(micron::cl::device &dev, Fn fn, Prepare prepare)
  {
    for ( usize i = 0; i < samples + 2; ++i ) {
      prepare();
      before = dev.stats();
      const u64 start = now_ns();
      check(fn());
      const auto &s = dev.stats();
      if ( s.blocking_calls == before.blocking_calls
           && (s.dispatches != before.dispatches || s.copied_bytes != before.copied_bytes || s.filled_bytes != before.filled_bytes
               || s.uploaded_bytes != before.uploaded_bytes) )
        check(dev.finish());
      const u64 elapsed = now_ns() - start;
      if ( !i ) first = elapsed;
      if ( i < 2 ) continue;
      usize j = i - 2;
      for ( ; j && timings[j - 1] > elapsed; --j ) timings[j] = timings[j - 1];
      timings[j] = elapsed;
    }
  }
};
}      // namespace gpu_bench
