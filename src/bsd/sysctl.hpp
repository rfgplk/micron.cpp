//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../syscall.hpp"
#include "../types.hpp"
#include "../memory/mman.hpp"
#include "sys/types.hpp"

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
  if ( !name || !*name ) return -error::invalid_arg;
  struct __key {
    const char *name;
    int group, item;
  };
  static constexpr __key keys[] = {
    { "kern.ostype", 1, 1 }, { "kern.osrelease", 1, 2 }, { "kern.osrevision", 1, 3 }, { "kern.version", 1, 4 }, { "kern.hostname", 1, 10 },
    { "kern.boottime", 1, 83 }, { "vm.loadavg", 2, 2 }, { "vm.uvmexp2", 2, 5 }, { "hw.machine", 6, 1 },
    { "hw.ncpu", 6, 3 }, { "hw.pagesize", 6, 7 }, { "hw.physmem64", 6, 13 }
  };
  for ( auto &key : keys ) {
    usize i = 0;
    while ( name[i] && name[i] == key.name[i] ) ++i;
    if ( !name[i] && !key.name[i] ) {
      const int mib[]{ key.group, key.item };
      return sysctl(mib, 2, out, len, value, size);
    }
  }

  // walk dynamic names through the kernel node directory
  struct __node {
    u32 flags;
    int number;
    char name[32];
    byte __rest[56];
  };
  __node query{};
  query.flags = 0x01000000;
  int mib[12]{};
  unsigned depth = 0;
  while ( *name ) {
    if ( depth == 12 ) return -error::invalid_arg;
    usize n = 0;
    while ( name[n] && name[n] != '.' ) ++n;
    if ( !n || n >= sizeof(query.name) ) return -error::invalid_arg;
    mib[depth] = -2;
    usize bytes = 0;
    auto r = sysctl(mib, depth + 1, nullptr, &bytes, &query, sizeof(query));
    if ( r < 0 || !bytes ) return r < 0 ? r : -error::no_entry;
    auto *mem = micron::mmap(nullptr, bytes, prot_read | prot_write, map_private | map_anon, -1, 0);
    if ( mmap_failed(mem) ) return reinterpret_cast<long>(mem);
    usize used = bytes;
    r = sysctl(mib, depth + 1, mem, &used, &query, sizeof(query));
    if ( !r ) {
      auto *nodes = reinterpret_cast<const __node *>(mem);
      for ( usize i = 0; i < used / sizeof(query); ++i ) {
        usize j = 0;
        while ( j < n && nodes[i].name[j] == name[j] ) ++j;
        if ( j == n && !nodes[i].name[j] ) {
          mib[depth] = nodes[i].number;
          break;
        }
      }
    }
    micron::munmap(mem, bytes);
    if ( r < 0 || mib[depth] < 0 ) return r < 0 ? r : -error::no_entry;
    ++depth;
    name += n;
    if ( *name && !*++name ) return -error::invalid_arg;
  }
  return sysctl(mib, depth, out, len, value, size);
}

template<class T>
inline T
sysctl_value(const char *name, T fallback = {}) noexcept
{
  T result{};
  usize size = sizeof(result);
  return sysctlbyname(name, &result, &size) == 0 ? result : fallback;
}
struct kinfo_proc {
  byte __p0[116];
  pid_t pid, ppid, sid, pgid;
  int tpgid;
  uid_t uid, ruid;
  gid_t gid, rgid, groups[16];
  byte __p1[144];
  i8 state;
  byte __p2[2];
  u8 nice;
  byte __p3[4];
  char comm[24];
  byte __p4[40];
  i32 rss, text, data, stack;
  byte __p5[8];
  u32 start_sec, start_usec, user_sec, user_usec, sys_sec, sys_usec;
  u64 counters[14];
  byte __p6[24];
  u64 threads;
  byte __p7[16];
  uid_t svuid;
  gid_t svgid;
  byte __p8[16];
  i64 vm_pages, mapped_pages;
};
static_assert(sizeof(kinfo_proc) == 680 && __builtin_offsetof(kinfo_proc, counters) == 480);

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
      visitor(p[i]);
    }
    return 0;
  });
}

struct vm_entry {
  u64 start, end, offset;
  u32 type, flags, count, wired, advice, attributes, protection, max_protection, refs, inheritance;
  u64 fileid, size, fsid, rdev;
  u32 vnode_type, mode;
  char path[1024];
};
static_assert(sizeof(vm_entry) == 1128);

template<class Fn>
inline long
__vm_map(Fn &&visitor, int pid = 0)
{
  const int mib[]{ 2, 16, 1, pid > 0 ? pid : static_cast<int>(micron::syscall(SYS_getpid)), sizeof(vm_entry) };
  return __sysctl_buffer(mib, 5, [&](const void *mem, usize n) -> long {
    if ( n % sizeof(vm_entry) ) return -error::wrong_file_type;
    const auto *p = static_cast<const vm_entry *>(mem);
    for ( usize i = 0; i < n / sizeof(*p); ++i ) {
      usize len = 0;
      while ( len < sizeof(p[i].path) && p[i].path[len] ) ++len;
      if ( len < sizeof(p[i].path) ) visitor(p[i], p[i].path, len);
    }
    return 0;
  });
}
}      // namespace micron::posix
