//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#pragma once

#include "../../errno.hpp"
#include "../../syscall.hpp"

namespace micron
{
namespace posix
{
inline int
execve(const char *path, char *const *argv, char *const *envp)
{
  return static_cast<int>(micron::syscall(SYS_execve, path, argv, envp));
}

inline int
execveat(int dirfd, const char *path, char *const argv[], char *const envp[], int flags)
{
  if ( !path || (flags & ~0x4200) ) return -error::invalid_arg;
  if ( (flags & 0x4000) && !*path ) return static_cast<int>(micron::syscall(SYS_fexecve, dirfd, argv, envp));
  const long fd = micron::syscall(SYS_openat, dirfd, path, 0x140000 | ((flags & 0x200) ? 0x100 : 0), 0);
  if ( fd < 0 ) return static_cast<int>(fd);
  const long r = micron::syscall(SYS_fexecve, fd, argv, envp);
  micron::syscall(SYS_close, fd);
  return static_cast<int>(r);
}

inline int
fexecve(int fd, char *const argv[], char *const envp[])
{
  if ( fd < 0 || argv == nullptr || envp == nullptr ) return -error::invalid_arg;
  return static_cast<int>(micron::syscall(SYS_fexecve, fd, argv, envp));      // AT_EMPTY_PATH
}

};      // namespace posix
};      // namespace micron
