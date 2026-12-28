//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../sysctl.hpp"
#include "time.hpp"
#include "cpu.hpp"

#include "../../syscall.hpp"
#include "../../types.hpp"

namespace micron
{

struct sysinfo {
  ~sysinfo() = default;

  sysinfo(void)
  {
    timespec_t now{};
    if ( clock_gettime(clock_uptime, now) == 0 ) uptime = static_cast<kernel_long_t>(now.tv_sec);
    totalram = static_cast<kernel_ulong_t>(posix::sysctl_value<u64>("hw.physmem"));
    const u64 page = static_cast<u64>(posix::sysctl_value<int>("hw.pagesize", 4096));
    struct vm_total {
      u64 vm, avm, rm, arm, vmshr, avmshr, rmshr, armshr, free;
      i16 queues[8];
    };
    const auto vm = posix::sysctl_value<vm_total>("vm.vmtotal");
    sharedram = static_cast<kernel_ulong_t>(vm.rmshr * page);
    freeram = static_cast<kernel_ulong_t>(posix::sysctl_value<u32>("vm.stats.vm.v_free_count") * page);
    totalswap = static_cast<kernel_ulong_t>(posix::sysctl_value<u64>("vm.swap_total"));
    if ( totalswap ) {
      // vm.swap_info has a dynamic MIB followed by a device index.
      const int lookup[] = { 0, 3 };
      int mib[24]{};
      usize len = sizeof(mib) - sizeof(int);
      if ( posix::sysctl(lookup, 2, mib, &len, "vm.swap_info", sizeof("vm.swap_info") - 1) == 0 ) {
        const auto last = static_cast<unsigned>(len / sizeof(int));
        for ( int i = 0; ; ++i ) {
          struct {
            u32 version;
            u64 dev;
            int flags, pages, used;
          } swap{};
          mib[last] = i;
          usize bytes = sizeof(swap);
          if ( posix::sysctl(mib, last + 1, &swap, &bytes) < 0 || bytes != sizeof(swap) || swap.version != 2 ) break;
          if ( swap.pages > swap.used ) freeswap += static_cast<kernel_ulong_t>(u64(swap.pages - swap.used) * page);
        }
      }
    }
    const int processes[]{ 1, 14, 8, 0 };      // KERN_PROC_PROC, one record per visible process
    posix::__sysctl_records(processes, 4, [&](const posix::kinfo_proc &) {
      if ( procs < 65535 ) ++procs;
    });
    bufferram = static_cast<kernel_ulong_t>(posix::sysctl_value<u64>("vfs.bufspace"));
    mem_unit = 1;
    struct { u32 avg[3]; long scale; } load{};
    usize n = sizeof(load);
    if ( posix::sysctlbyname("vm.loadavg", &load, &n) == 0 && load.scale )
      for ( int i = 0; i < 3; ++i ) loads[i] = static_cast<kernel_ulong_t>((u64(load.avg[i]) << 16) / static_cast<u64>(load.scale));
  }

  sysinfo(const sysinfo &) = default;
  sysinfo(sysinfo &&) = default;
  sysinfo &operator=(const sysinfo &) = default;
  sysinfo &operator=(sysinfo &&) = default;

  kernel_long_t uptime = 0;              /* Seconds since boot */
  kernel_ulong_t loads[3] = { 0, 0, 0 }; /* 1, 5, and 15 minute load averages */
  kernel_ulong_t totalram = 0;           /* Total usable main memory size */
  kernel_ulong_t freeram = 0;            /* Available memory size */
  kernel_ulong_t sharedram = 0;          /* Amount of shared memory */
  kernel_ulong_t bufferram = 0;          /* Memory used by buffers */
  kernel_ulong_t totalswap = 0;          /* Total swap space size */
  kernel_ulong_t freeswap = 0;           /* swap space still available */
  u16 procs = 0;                         /* Number of current processes */
  u16 pad = 0;                           /* Explicit padding for m68k */
  kernel_ulong_t totalhigh = 0;          /* Total high memory size */
  kernel_ulong_t freehigh = 0;           /* Available high memory size */
  u32 mem_unit = 0;                      /* Memory unit size in bytes */
};

static_assert(sizeof(sysinfo) == (sizeof(kernel_ulong_t) == 4 ? 56 : 112));

constexpr const static int __max_cpus = 65535;
constexpr const static int __bits_size = posix::cpu_bits_size(65535);

constexpr int
getpagesize(void)
{
  return __micron_page_size_default;
}

inline usize
getpagesizelive(void) noexcept
{
  static usize cached = 0;
  if ( usize size = __atomic_load_n(&cached, __ATOMIC_RELAXED) ) return size;
  const usize ps = static_cast<usize>(posix::sysctl_value<int>("hw.pagesize", getpagesize()));
  __atomic_store_n(&cached, ps, __ATOMIC_RELAXED);
  return ps;
}

inline long int
get_phys_pages(void)
{
  const u64 pages = posix::sysctl_value<u64>("hw.physmem") / getpagesizelive();
  return pages <= static_cast<u64>(__LONG_MAX__) ? static_cast<long>(pages) : -1;
}

// again NO idea why the STL doesn't have this
struct resources {
  usize memory;
  usize free_memory;
  usize shared_memory;
  usize buffer_memory;
  usize total_memory;
  usize total_swap;
  usize free_swap;
  usize procs;
  usize mem_unit;

  resources() { __impl_rs(); }

  resources(const resources &) = default;
  resources(resources &&) = default;
  resources &operator=(resources &&) = default;
  resources &operator=(const resources &) = default;

  resources &
  operator()(void)
  {
    __impl_rs();      // update
    return *this;
  }

  void
  reload(void)
  {
    __impl_rs();
  }

private:
  inline void
  __impl_rs(void)
  {
    sysinfo info;
    memory = info.totalram;
    free_memory = info.freeram;
    shared_memory = info.sharedram;
    buffer_memory = info.bufferram;
    total_memory = info.totalram;
    total_swap = info.totalswap;
    free_swap = info.freeswap;
    procs = info.procs;
    mem_unit = info.mem_unit;
  }
};
};      // namespace micron
