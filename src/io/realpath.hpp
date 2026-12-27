//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../linux/sys/fcntl.hpp"
#include "../linux/sys/limits.hpp"
#include "../string/strings.hpp"
#include "../syscall.hpp"
#include "../types.hpp"
#include "os/iosys.hpp"

namespace micron
{
namespace io
{

inline max_t
__realpath_into(const char *path, char *dst, usize dstcap)
{
  if ( !path || !dst || !dstcap ) return -error::invalid_arg;
  posix::auto_fd fd{ posix::openat(posix::at_fdcwd, path, posix::o_path | posix::o_cloexec, 0) };
  if ( !fd ) return fd.raw();

  char proc_path[32] = "/proc/self/fd/";
  usize end = sizeof("/proc/self/fd/") - 1;
  char digits[10];
  usize count = 0;
  i32 n = fd.raw();
  do {
    digits[count++] = static_cast<char>('0' + n % 10);
    n /= 10;
  } while ( n );
  while ( count ) proc_path[end++] = digits[--count];

  // readlinkat does not append NUL. Give it the whole buffer so exact fits
  // (cap - 1 bytes plus NUL) are distinguishable from truncation.
  const usize cap = dstcap < posix::path_max ? dstcap : posix::path_max;
  max_t len = posix::readlinkat(posix::at_fdcwd, proc_path, dst, cap);
  if ( len < 0 ) return len;
  if ( static_cast<usize>(len) >= cap ) {
    dst[0] = '\0';
    return -error::name_too_long;
  }
  dst[len] = '\0';
  return len;
}

inline char *
realpath_into(const char *__restrict path, char *__restrict dst, usize dstcap)
{
  return __realpath_into(path, dst, dstcap) < 0 ? nullptr : dst;
}

inline char *
realpath(const char *__restrict path, char *__restrict resolved_path)
{
  if ( resolved_path ) return realpath_into(path, resolved_path, posix::path_max);

#if defined(__micron_arch_width_32)
  max_t __m = micron::syscall(SYS_mmap2, nullptr, posix::path_max, prot_read | prot_write, map_private | map_anonymous, -1, 0);
#else
  max_t __m = micron::syscall(SYS_mmap, nullptr, posix::path_max, prot_read | prot_write, map_private | map_anonymous, -1, 0);
#endif
  if ( micron::syscall_failed(static_cast<long>(__m)) ) return nullptr;
  char *buf = reinterpret_cast<char *>(__m);
  if ( !realpath_into(path, buf, posix::path_max) ) {
    micron::syscall(SYS_munmap, buf, posix::path_max);
    return nullptr;
  }
  return buf;
}

template<usize N = posix::path_max, usize M, typename T>
inline sstring<N>
realpath(const sstring<M, T> &path)
{
  sstring<N> result;
  char *res = realpath_into(path.c_str(), result.data(), N * sizeof(schar));

  if ( !res ) {
    result.clear();
    return result;
  }

  result.adjust_size();
  return result;
}

template<usize N, typename T = schar>
inline char *
realpath(const char *path, sstring<N, T> &resolved)
{
  char *res = realpath_into(path, resolved.data(), N * sizeof(T));
  if ( res ) {
    resolved.adjust_size();
  } else {
    resolved.clear();
  }
  return res;
}

template<usize N, typename T = schar, usize M, typename U>
inline char *
realpath(const sstring<M, U> &path, sstring<N, T> &resolved)
{
  return realpath(path.c_str(), resolved);
}

};      // namespace io

// all io code lives in micron::io as of io_v3
using io::realpath;

};      // namespace micron
