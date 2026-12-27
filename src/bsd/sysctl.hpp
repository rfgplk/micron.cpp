//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../syscall.hpp"
#include "../types.hpp"
#include "../memory/mman.hpp"
#include "sys/resource.hpp"

namespace micron::posix
{
inline long
sysctl(const int *name, unsigned count, void *out, usize *len, const void *value = nullptr, usize size = 0) noexcept
{
  return micron::syscall(SYS___sysctl, name, count, out, len, value, size);
}

inline long
sysctlbyname(const char *name, void *out, usize *len, const void *value = nullptr, usize size = 0) noexcept
{
  usize n = 0;
  while ( name[n] ) ++n;
  return micron::syscall(SYS___sysctlbyname, name, n, out, len, value, size);
}

template<class T>
inline T
sysctl_value(const char *name, T fallback = {}) noexcept
{
  T result{};
  usize size = sizeof(result);
  return sysctlbyname(name, &result, &size) == 0 ? result : fallback;
}
// the leading size is part of the kernel record
struct kinfo_proc {
  int size;
  byte __p0[4 + 8 * sizeof(void *)];
  pid_t pid, ppid, pgid;
  int tpgid, sid;
  byte __p1[76];
  uid_t uid, ruid, svuid;
  gid_t rgid, svgid;
  byte __p2[4];
  gid_t groups[16];
  unsigned long vm_size, rss, rss_limit, text, data, stack;
  byte __p3[24];
  u64 runtime;
  timeval_t start;
  byte __p4[4 + 4 * sizeof(long)];
  char state, nice;
  byte __p5[4];
  char tdname[17];
  byte __p6[36];
  char comm[20];
  byte __p7[35];
  char moretdname[4];
  byte __p8[90];
  int threads, tid;
  byte __p9[4];
  rusage_t usage, children;
  byte __p10[24 * sizeof(long)];
};
static_assert(sizeof(kinfo_proc) == (sizeof(long) == 4 ? 768 : 1088) && __builtin_offsetof(kinfo_proc, usage) == (sizeof(long) == 4 ? 528 : 608));

template<class Fn>
inline long
__sysctl_buffer(const int *mib, unsigned count, Fn &&visitor)
{
  for ( int retry = 0; retry < 4; ++retry ) {
    usize n = 0;
    long r = sysctl(mib, count, nullptr, &n);
    if ( r < 0 || !n ) return r;
    if ( n > ~usize(0) - sizeof(kinfo_proc) * 8 ) return -error::overflow;
    const usize cap = n + sizeof(kinfo_proc) * 8;
    auto *mem = micron::mmap(nullptr, cap, prot_read | prot_write, map_private | map_anon, -1, 0);
    if ( mmap_failed(mem) ) return reinterpret_cast<long>(mem);
    n = cap;
    r = sysctl(mib, count, mem, &n);
    if ( r == 0 ) {
      r = visitor(mem, n);
    }
    micron::munmap(mem, cap);
    if ( r != -error::out_of_memory ) return r;
  }
  return -error::try_again;
}

template<class Fn>
inline long
__sysctl_records(const int *mib, unsigned count, Fn &&visitor)
{
  return __sysctl_buffer(mib, count, [&](const void *mem, usize n) -> long {
    if ( n % sizeof(kinfo_proc) ) return -error::wrong_file_type;
    auto *p = static_cast<const kinfo_proc *>(mem);
    for ( usize i = 0; i < n / sizeof(*p); ++i ) {
      if ( p[i].size != sizeof(*p) ) return -error::wrong_file_type;
      visitor(p[i]);
    }
    return 0;
  });
}

// kern.proc.vmmap uses packed, variable-length kinfo_vmentry records.
struct vm_entry {
  i32 size, type;
  u64 start, end, offset;
  u64 fileid;
  u32 fsid, flags;
  i32 resident, private_resident, protection;
  byte __p1[76];
};
static_assert(sizeof(vm_entry) == 136);

template<class Fn>
inline long
__vm_map(Fn &&visitor)
{
  const int mib[]{ 1, 14, 32, static_cast<int>(micron::syscall(SYS_getpid)) };
  return __sysctl_buffer(mib, 4, [&](const void *mem, usize n) -> long {
    const auto *p = static_cast<const byte *>(mem);
    while ( n ) {
      if ( n < sizeof(vm_entry) ) return -error::wrong_file_type;
      const auto &v = *reinterpret_cast<const vm_entry *>(p);
      if ( v.size <= static_cast<int>(sizeof(v)) || usize(v.size) > n || v.size % 8 ) return -error::wrong_file_type;
      const usize record_size = static_cast<usize>(v.size);
      const auto *path = reinterpret_cast<const char *>(p + sizeof(v));
      usize length = 0;
      while ( length < record_size - sizeof(v) && path[length] ) ++length;
      if ( length < record_size - sizeof(v) ) visitor(v, path, length);
      p += record_size;
      n -= record_size;
    }
    return 0;
  });
}
}      // namespace micron::posix
