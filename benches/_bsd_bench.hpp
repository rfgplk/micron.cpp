//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include <micron/bsd/sys/resource.hpp>
#include <micron/bsd/sys/time.hpp>
#include <micron/syscall.hpp>

// FreeBSD 15.2 process counters. The kernel assigns hwpmc a syscall number
// when the module loads. Never hard-code the slot seen on the build host.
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

inline long
__pmc(int op, void *arg)
{
  static const int number = [] {
    struct module_stat {
      int version;
      char name[1024];
      int refs, id;
      alignas(8) int data[2];
    } info{};
    static_assert(sizeof(info) == 1048 && __builtin_offsetof(module_stat, data) == 1040);
    info.version = sizeof(info);
    const long id = micron::syscall(SYS_modfind, "hwpmc");
    if ( id < 0 || micron::syscall(SYS_modstat, id, &info) < 0 || info.data[0] <= 0 )
      __fail("benchmark requires the FreeBSD hwpmc module\n");
    return info.data[0];
  }();
  return micron::syscall(number, op, arg);
}

enum __pmc_op { __allocate = 7, __release = 11, __rw = 12, __start = 14, __stop = 15 };

template<u32 Intel, u32 Arm> class __event
{
  u32 id = ~0u;
  u64 value = 0;

  u64 read() const
  {
    struct {
      u32 flags, counter;
      u64 count;
    } req{ 0x20, id, 0 };      // PMC_F_OLDVALUE
    if ( __pmc(__rw, &req) < 0 ) __fail("hwpmc read failed\n");
    return req.count;
  }

public:
  __event() = default;
  __event(const __event &) = delete;
  ~__event()
  {
    if ( id == ~0u ) return;
    __pmc(__stop, &id);
    __pmc(__release, &id);
  }

  void open()
  {
    if ( id != ~0u ) return;
    struct pmc_op_pmcallocate {
      u32 caps, cpu, pm_class, event, flags, mode, counter;
      u64 count, config[4];
    } req{};
    static_assert(sizeof(req) == 72 && __builtin_offsetof(pmc_op_pmcallocate, config) == 40);
    req.caps = 0x62;       // user, read, write
    req.cpu = ~0u;         // PMC_CPU_ANY
    req.flags = 0x200;     // PMC_F_EV_PMU
    req.mode = 3;          // PMC_MODE_TC
#if defined(__micron_arch_arm64)
    req.pm_class = 0x11;   // ARMV8
    req.config[0] = Arm;
#else
    req.pm_class = 7;      // Intel architectural programmable counters
    if constexpr ( Intel == 0 ) __fail("this cache event requires a CPU-specific PMC selector\n");
    req.config[0] = Intel | (1u << 16);
#endif
    if ( __pmc(__allocate, &req) < 0 ) __fail("hwpmc allocation failed, check permissions, event support and counter availability\n");
    id = req.counter;
    if ( __pmc(__start, &id) < 0 ) __fail("hwpmc start failed\n");
  }

  void begin() { value = read(); }
  void end() { value = read() - value; }

  u64 retrieve() const { return value; }
};

// Intel architectural and Arm PMUv3 event numbers. Some PMUs omit events.
using hardware_cycles = __event<0x3c, 0x11>;
using hardware_instructions = __event<0xc0, 0x08>;
using branches = __event<0xc4, 0x21>;
using branch_misses = __event<0xc5, 0x22>;
using llcache = __event<0x4f2e, 0x32>;
using llcache_miss = __event<0x412e, 0x33>;
// These Intel selectors depend on the microarchitecture. Require an
// explicit event + unit mask instead of silently reporting a different event.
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
