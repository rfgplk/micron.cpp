//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../syscall.hpp"
#include "../../types.hpp"

#include "system.hpp"

namespace micron
{
namespace posix
{
struct mount_iovec {
  void *base;
  usize len;
};

inline i32
mount(const char *type, const char *path, i32 flags, const void *data, usize length)
{
  return static_cast<i32>(micron::syscall(SYS___mount50, type, path, flags, data, length));
}

inline i32
mount(const char *type, const char *path, i32 flags, const void *data)
{
  if ( data ) return -error::op_not_supported;
  return static_cast<i32>(micron::syscall(SYS___mount50, type, path, flags, nullptr, 0));
}

inline i32
nmount(const mount_iovec *, unsigned, i32)
{
  return -error::op_not_supported;
}

inline i32
unmount(const char *path, i32 flags = 0)
{
  return static_cast<i32>(micron::syscall(SYS_unmount, path, flags));
}

inline i32 umount(const char *path) { return unmount(path); }
}      // namespace posix
}      // namespace micron
