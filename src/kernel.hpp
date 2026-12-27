//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "bits/__arch.hpp"
#if defined(__micron_arch_wasm32)
#error "micron: FreeBSD kernel interfaces are unavailable in WebAssembly"
#else

#include "atomic/intrin.hpp"
#include "syscall.hpp"
#include "types.hpp"

namespace micron
{
namespace kernel
{

constexpr u32
ver(u32 maj, u32 min = 0, u32 patch = 0) noexcept
{
  if ( maj > 255 ) maj = 255;
  if ( min > 255 ) min = 255;
  if ( patch > 255 ) patch = 255;
  return (maj << 16) | (min << 8) | patch;
}

inline constexpr u32 baseline = __micron_freebsd_major < 15 ? ver(14, 5) : ver(15, 2);

#if defined(MICRON_MIN_KERNEL_MAJOR)
#if !defined(MICRON_MIN_KERNEL_MINOR)
#define MICRON_MIN_KERNEL_MINOR 0
#endif
#if !defined(MICRON_MIN_KERNEL_PATCH)
#define MICRON_MIN_KERNEL_PATCH 0
#endif
inline constexpr u32 floor_version = ver(MICRON_MIN_KERNEL_MAJOR, MICRON_MIN_KERNEL_MINOR, MICRON_MIN_KERNEL_PATCH);
#else
inline constexpr u32 floor_version = baseline;
#endif
static_assert(floor_version >= baseline, "MICRON_MIN_KERNEL_* is below the target baseline");

namespace __impl
{

constexpr u32
__parse_release(const char *s) noexcept
{
  u32 part[3]{ 0, 0, 0 };
  usize i = 0;
  for ( usize p = 0; p < 3; p++ ) {
    if ( s[i] < '0' || s[i] > '9' ) break;
    u32 acc = 0;
    for ( ; s[i] >= '0' && s[i] <= '9'; i++ ) {
      acc = acc * 10 + static_cast<u32>(s[i] - '0');
      if ( acc > 255 ) acc = 255;
    }
    part[p] = acc;
    if ( s[i] != '.' ) break;
    i++;
  }
  if ( part[0] == 0 ) return 0;
  return ver(part[0], part[1], part[2]);
}

constexpr u32
__bucket(u32 v) noexcept
{
  return v < floor_version ? floor_version : v;
}

inline u32 __version_slot = 0;

[[gnu::cold]] [[gnu::noinline]] inline u32
__detect(void) noexcept
{
  char release[64]{};
  const int name[] = { 1, 2 };
  usize n = sizeof(release);
  const long r = micron::syscall(SYS___sysctl, name, 2, release, &n, nullptr, 0);
  const u32 v = __bucket(r < 0 ? 0 : __parse_release(release));
  atom::store(&__version_slot, v, micron::atomic_relaxed);
  return v;
}
};      // namespace __impl

[[gnu::always_inline]] inline u32
version(void) noexcept
{
  u32 v = atom::load(&__impl::__version_slot, micron::atomic_relaxed);
  if ( v != 0 ) [[likely]]
    return v;
  return __impl::__detect();
}

[[gnu::always_inline]] inline bool
since(u32 v) noexcept
{
  if ( v <= floor_version ) return true;
  return version() >= v;
}

[[gnu::always_inline]] inline bool
since(u32 maj, u32 min, u32 patch = 0) noexcept
{
  return since(ver(maj, min, patch));
}

inline bool
has(u32 release) noexcept
{
  return since(release);
}
}      // namespace kernel
}      // namespace micron
#endif
