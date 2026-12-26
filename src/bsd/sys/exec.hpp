//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#pragma once

#include "../../errno.hpp"
#include "../../syscall.hpp"
#include "fcntl.hpp"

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
  if ( !path || (flags & ~(at_empty_path | at_symlink_nofollow)) ) return -error::invalid_arg;
  if ( (flags & at_empty_path) && !*path ) return static_cast<int>(micron::syscall(SYS_fexecve, dirfd, argv, envp));
  const long fd = micron::syscall(SYS_openat, dirfd, path, o_exec | o_cloexec | ((flags & at_symlink_nofollow) ? o_nofollow : 0), 0);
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
