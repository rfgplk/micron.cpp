//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bsd/sys/fcntl.hpp"
#include "../bsd/sys/limits.hpp"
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
  // __realpathat returns success, not the length. Resolve into a full-size
  // buffer for small callers so an exact fit includes the terminating NUL.
  char scratch[posix::path_max];
  char *out = dstcap >= sizeof(scratch) ? dst : scratch;
  const max_t r = micron::syscall(SYS___realpathat, posix::at_fdcwd, path, out, sizeof(scratch), 0);
  if ( r < 0 ) return r;
  usize len = 0;
  while ( len < sizeof(scratch) && out[len] ) ++len;
  if ( len >= dstcap || len == sizeof(scratch) ) {
    dst[0] = '\0';
    return -error::name_too_long;
  }
  if ( out != dst ) __builtin_memcpy(dst, out, len + 1);
  return static_cast<max_t>(len);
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

  max_t __m = micron::syscall(SYS_mmap, nullptr, posix::path_max, prot_read | prot_write, map_private | map_anonymous, -1, 0LL);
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
