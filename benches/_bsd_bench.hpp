//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include <micron/bsd/sys/resource.hpp>
#include <micron/bsd/sys/time.hpp>
#include <micron/syscall.hpp>

namespace bbench
{
struct quiet { };

template<usize N> [[noreturn]] inline void
__fail(const char (&message)[N])
{
  micron::syscall(SYS_write, 2, message, N - 1);
  micron::syscall(SYS_exit, 2);
  __builtin_unreachable();
}

// netbsd does not expose the freebsd process counter interface
template<u32 Intel, u32 Arm> class __event
{
public:
  void open() { __fail("hardware counters unavailable on NetBSD\n"); }
  void begin() { open(); }
  void end() { open(); }
  u64 retrieve() const { __fail("hardware counters unavailable on NetBSD\n"); }
};

using hardware_cycles = __event<0x3c, 0x11>;
using hardware_instructions = __event<0xc0, 0x08>;
using branches = __event<0xc4, 0x21>;
using branch_misses = __event<0xc5, 0x22>;
using llcache = __event<0x4f2e, 0x32>;
using llcache_miss = __event<0x412e, 0x33>;
#ifndef MICRON_PMC_L1D
#define MICRON_PMC_L1D 0
#endif
#ifndef MICRON_PMC_L1D_MISS
#define MICRON_PMC_L1D_MISS 0
#endif
#ifndef MICRON_PMC_DTLB_MISS
#define MICRON_PMC_DTLB_MISS 0
#endif
using level1d = __event<MICRON_PMC_L1D, 0x04>;
using level1d_miss = __event<MICRON_PMC_L1D_MISS, 0x03>;
using dtlb_miss = __event<MICRON_PMC_DTLB_MISS, 0x05>;

class page_faults
{
  u64 value = 0;
  static u64 count()
  {
    micron::posix::rusage_t usage{};
    if ( micron::posix::getrusage(0, usage) < 0 ) __fail("getrusage failed\n");
    return usage.ru_majflt + usage.ru_minflt;
  }

public:
  void open() { }
  void begin() { value = count(); }
  void end() { value = count() - value; }
  u64 retrieve() const { return value; }
};

template<class... E> struct event_group : private E... {
  explicit event_group(quiet) { }
  void open() { (E::open(), ...); }
  void begin() { (E::begin(), ...); }
  void end() { (E::end(), ...); }
  template<class T> T &get() { return static_cast<T &>(*this); }
};

struct measurement { u64 time; };

template<class Fn>
inline measurement
benchmark_batch(Fn &&fn)
{
  micron::timespec_t start{}, end{};
  micron::clock_gettime(micron::clock_monotonic, start);
  fn();
  micron::clock_gettime(micron::clock_monotonic, end);
  return { static_cast<u64>((end.tv_sec - start.tv_sec) * 1000000000 + end.tv_nsec - start.tv_nsec) };
}
}      // namespace bbench
