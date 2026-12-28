//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "bits/__arch.hpp"

#ifndef __MICRON
#define __MICRON
#define __MICRONTL
#endif

// reference this for exact ABI compatibility rather than the VERSIONs below
constexpr static const int MICRON_ABI = 9;
// not bumping the abi even though large mutex changes have been applied, they are generally backwards compatible(ish)

// One hexadecimal digit each for major, minor, patch and hotfix.
constexpr static const int MICRON_VERSION_MAJOR = 0x1000;
constexpr static const int MICRON_VERSION_MINOR = 0x0C00;
constexpr static const int MICRON_VERSION_PATCH = 0x0000;
constexpr static const int MICRON_VERSION_HOTFIX = 0x0000;

enum kernel_support : int { kernel_linux = 0, kernel_darwin = 1, kernel_obsd, kernel_netbsd, kernel_freebsd, kernel_none };

#if defined(__micron_os_linux)
constexpr static const int MICRON_KERNEL_TYPE = kernel_linux;
constexpr static const char MICRON_KERNEL_NAME[] = "Linux";
#elif defined(__micron_os_freebsd)
constexpr static const int MICRON_KERNEL_TYPE = kernel_freebsd;
constexpr static const char MICRON_KERNEL_NAME[] = "FreeBSD";
#elif defined(__micron_os_netbsd)
constexpr static const int MICRON_KERNEL_TYPE = kernel_netbsd;
constexpr static const char MICRON_KERNEL_NAME[] = "NetBSD";
#elif defined(__micron_os_wasm) || defined(__micron_os_metal)
constexpr static const int MICRON_KERNEL_TYPE = kernel_none;
constexpr static const char MICRON_KERNEL_NAME[] = "none";
#endif

template<int __major, int __minor, int __patch>
constexpr bool
is_version()
{
  if constexpr ( __major == MICRON_VERSION_MAJOR and __minor == MICRON_VERSION_MINOR and __patch == MICRON_VERSION_PATCH ) return true;
  return false;
}

template<int __hotfix>
constexpr bool
is_hotfix()
{
  if constexpr ( __hotfix == MICRON_VERSION_HOTFIX ) return true;
  return false;
}

constexpr int
get_version(void)
{
  return MICRON_VERSION_MAJOR | MICRON_VERSION_MINOR | MICRON_VERSION_PATCH | MICRON_VERSION_HOTFIX;
}
