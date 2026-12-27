//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#pragma once

#include "../../bits/__arch.hpp"
#include "../../types.hpp"
#include "../sys/types.hpp"

#include "../io/io_structs.hpp"

#include "../../memory/cmemory/memcmp.hpp"

#include "fcntl.hpp"
#include "stat_structs.hpp"

namespace micron
{
namespace posix
{
inline auto
fstatat(posix::fd_t dirfd, const char *__restrict name, stat_t &__restrict buf, int flags) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_fstatat, dirfd.fd, name, &buf, flags));
}

inline auto
fstatat(int dirfd, const char *__restrict name, stat_t &__restrict buf, int flags) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_fstatat, dirfd, name, &buf, flags));
}

inline auto
fstat(posix::fd_t fd, stat_t &buf) -> i32
{
  return static_cast<i32>(micron::syscall(SYS___fstat50, fd.fd, &buf));
}

inline auto
fstat(int fd, stat_t &buf) -> i32
{
  return static_cast<i32>(micron::syscall(SYS___fstat50, fd, &buf));
}

inline auto
lstat(const char *path, stat_t &buf) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_fstatat, at_fdcwd, path, &buf, at_symlink_nofollow));
}

inline auto
stat(const char *path, stat_t &buf) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_fstatat, at_fdcwd, path, &buf, 0));
}

};      // namespace posix
};      // namespace micron
