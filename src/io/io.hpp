//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../memory/memory.hpp"
#include "../types.hpp"
#include "__std.hpp"
#include "os/iosys.hpp"

#include "../errno.hpp"

#include "stream.hpp"

#include "../simd/bitwise.hpp"

#include "../concepts.hpp"

//^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
// general io:: high level functions
// unlike the code from posix/io and posix/
// these fns include safety checks
// 0.6 each functions now has a raw i32 fd fd_t and T& overload

// NOTE: on naming conventions:
// all functions starting with f are buffered
// functions ending in d (where d isn't part of the noun of the name) are direct (ie. nonblocking)
// functions without a prefix are syscall maps

namespace micron
{
namespace io
{
template<typename T>
concept has_set_size = requires(T t, usize n) {
  { t.set_size(n) };
};

// no seeking alignment, just read
template<typename T>
max_t
read(i32 fd, T *buf, usize cnt)
{
  if ( buf == nullptr ) [[unlikely]]
    return -error::invalid_arg;
  if ( fd < 0 ) return -error::bad_file_number;
  return posix::read(fd, buf, cnt);
}

template<typename T>
max_t
read(fd_t fd, T *buf, usize cnt)
{
  if ( buf == nullptr ) [[unlikely]]
    return -error::invalid_arg;
  if ( fd.invalid() ) [[unlikely]]
    return -error::bad_file_number;
  return posix::read(fd.fd, buf, cnt);
}

template<typename T>
max_t
read(i32 fd, T &buf, usize cnt)
{
  if ( fd < 0 ) return -error::bad_file_number;
  if constexpr ( !micron::is_pointer_v<T> )
    if ( cnt > sizeof(T) ) return -error::invalid_arg;
  return posix::read(fd, buf, cnt);
}

template<typename T>
max_t
read(fd_t fd, T &buf, usize cnt)
{
  if ( fd.invalid() ) [[unlikely]]
    return -error::bad_file_number;
  if constexpr ( !micron::is_pointer_v<T> )
    if ( cnt > sizeof(T) ) return -error::invalid_arg;
  return posix::read(fd.fd, buf, cnt);
}

template<typename T, usize N>
max_t
read(i32 fd, T (&buf)[N])
{
  if ( fd < 0 ) return -error::bad_file_number;
  return posix::read(fd, buf, N * sizeof(T));
}

template<typename T, usize N>
max_t
read(fd_t fd, T (&buf)[N])
{
  if ( fd.invalid() ) return -error::bad_file_number;
  return posix::read(fd.fd, buf, N * sizeof(T));
}

template<is_iterable_container T>
  requires(micron::is_fundamental_v<typename T::value_type>)
max_t
read(i32 fd, T &buf, const usize cnt)
{
  if ( fd < 0 ) return -error::bad_file_number;
  if ( cnt > __read_capacity(buf) ) return -error::invalid_arg;
  return __read_count(buf, posix::read(fd, buf.data(), cnt));
}

template<is_iterable_container T>
  requires(micron::is_fundamental_v<typename T::value_type>)
max_t
read(fd_t fd, T &buf, const usize cnt)
{
  return io::read(fd.fd, buf, cnt);
}

template<is_iterable_container T>
  requires(micron::is_fundamental_v<typename T::value_type>)
max_t
read(i32 fd, T &buf)
{
  if ( fd < 0 ) return -error::bad_file_number;
  if constexpr ( has_set_size<T> && requires(T t, usize n) { t.reserve(n); } ) {
    const auto sz = posix::lseek(fd, 0, posix::seek_end);
    if ( sz > 0 ) {
      const auto reset = posix::lseek(fd, 0, posix::seek_set);
      if ( reset < 0 ) return reset;
      if ( static_cast<u64>(sz) > static_cast<u64>(~usize(0)) ) return -error::overflow;
      const usize need = static_cast<usize>(sz);
      constexpr usize width = sizeof(typename T::value_type);
      if ( need > __read_capacity(buf) ) {
        const usize elems = need / width + (need % width != 0);
        constexpr usize nul = is_string<T> ? 1 : 0;
        if ( elems > ~usize(0) / width - nul ) return -error::overflow;
        buf.reserve(elems + nul);
        if ( need > __read_capacity(buf) ) return -error::invalid_arg;
      }
      usize got = 0;
      while ( got < need ) {
        const max_t r = posix::read(fd, reinterpret_cast<byte *>(buf.data()) + got, need - got);
        if ( r == -error::interrupted ) continue;
        if ( r < 0 && !got ) return r;
        if ( r <= 0 ) break;
        got += static_cast<usize>(r);
      }
      buf.set_size(got / width);
      return static_cast<max_t>(got);
    }
  }
  return io::read(fd, buf, __read_capacity(buf));
}

template<is_iterable_container T>
  requires(micron::is_fundamental_v<typename T::value_type>)
max_t
read(fd_t fd, T &buf)
{
  return io::read(fd.fd, buf);
}

template<typename T = byte>
max_t
write(i32 fd, const T *buf, usize cnt)
{
  if ( buf == nullptr ) [[unlikely]]
    return -error::invalid_arg;
  if ( fd < 0 ) return -error::bad_file_number;
  return posix::write(fd, buf, cnt);
}

template<typename T = byte>
max_t
write(fd_t fd, const T *buf, usize cnt)
{
  if ( buf == nullptr ) [[unlikely]]
    return -error::invalid_arg;
  if ( fd.invalid() ) return -error::bad_file_number;
  return posix::write(fd, buf, cnt);
}

template<typename T = byte>
max_t
write(i32 fd, const T &buf, usize cnt)
{
  if ( fd < 0 ) return -error::bad_file_number;
  if constexpr ( is_iterable_container<T> ) {
    if ( cnt > buf.size() * sizeof(typename T::value_type) ) return -error::invalid_arg;
    return posix::write(fd, buf.data(), cnt);
  } else if constexpr ( !micron::is_pointer_v<T> ) {
    if ( cnt > sizeof(T) ) return -error::invalid_arg;
  }
  return posix::write(fd, buf, cnt);
}

template<typename T = byte>
max_t
write(fd_t fd, const T &buf, usize cnt)
{
  return io::write(fd.fd, buf, cnt);
}

template<typename T, usize N>
max_t
write(i32 fd, const T (&buf)[N])
{
  if ( fd < 0 ) return -error::bad_file_number;
  return posix::write(fd, buf, N * sizeof(T));
}

template<typename T, usize N>
max_t
write(fd_t fd, const T (&buf)[N])
{
  if ( fd.invalid() ) return -error::bad_file_number;
  return posix::write(fd, buf, N * sizeof(T));
}

template<is_iterable_container T>
  requires(micron::is_fundamental_v<typename T::value_type>)
max_t
write(i32 fd, T &buf, const usize cnt)
{
  if ( fd < 0 ) return -error::bad_file_number;
  if ( cnt > buf.size() * sizeof(typename T::value_type) ) return -error::invalid_arg;
  return posix::write(fd, buf.data(), cnt);
}

template<is_iterable_container T>
  requires(micron::is_fundamental_v<typename T::value_type>)
max_t
write(fd_t fd, T &buf, const usize cnt)
{
  return io::write(fd.fd, buf, cnt);
}

template<typename T = byte>
max_t
fwrited(T *ptr, usize num, const fd_t &handle)
{
  if ( handle.has_error() or handle.closed() ) return -error::bad_file_number;
  return io::write(handle.fd, ptr, num);
}

template<typename T = byte>
max_t
fwrited(T &ptr, usize num, const fd_t &handle)
{
  if ( handle.has_error() or handle.closed() ) return -error::bad_file_number;
  return io::write(handle.fd, ptr, num);
}

inline max_t
__fwrite_bytes(const byte *ptr, usize n, const fd_t &handle)
{
  if ( handle.invalid() ) return -error::bad_file_number;
  if ( !ptr && n ) return -error::invalid_arg;
  if ( n > static_cast<usize>(__INTMAX_MAX__) ) return -error::overflow;
  if ( !n ) return 0;
  auto write_all = [&]() -> max_t {
    const max_t r = posix::write_all(handle, ptr, n);
    return r < 0 || static_cast<usize>(r) == n ? r : -error::io_error;
  };
  const bool out = handle == stdout;
  auto *buffer = out ? __global_buffer_stdout : handle == stderr ? __global_buffer_stderr : nullptr;
  if ( !buffer ) return write_all();
  micron::lock_guard guard(out ? __stdout_mutex : __stderr_mutex);
  if ( n >= static_cast<usize>(buffer->remaining()) ) {
    if ( max_t r = __drain_std(*buffer, handle); r < 0 ) return r;
    if ( n >= buffer->max_size() ) return write_all();
  }
  buffer->append(ptr, n);
  if ( (!out || __stdout_line_buffered) && simd::any_set_128(ptr, n, __global_buffer_flush) ) {
    if ( max_t r = __drain_std(*buffer, handle); r < 0 ) return r;
  }
  return static_cast<max_t>(n);
}

template<typename T = byte>
max_t
fwrite(T &ref, usize num, const fd_t &handle)
{
  if constexpr ( is_iterable_container<micron::remove_cv_t<T>> ) {
    if ( num > ref.size() * sizeof(typename T::value_type) ) return -error::invalid_arg;
    return __fwrite_bytes(reinterpret_cast<const byte *>(ref.data()), num, handle);
  } else {
    if ( num > sizeof(T) ) return -error::invalid_arg;
    return __fwrite_bytes(reinterpret_cast<const byte *>(micron::addressof(ref)), num, handle);
  }
}

template<typename T = byte>
max_t
fwrite(T *ptr, usize num, const fd_t &handle)
{
  if ( !ptr ) return -error::invalid_arg;
  if ( num > ~usize(0) / sizeof(T) ) return -error::overflow;
  const max_t r = __fwrite_bytes(reinterpret_cast<const byte *>(ptr), num * sizeof(T), handle);
  return r < 0 ? r : static_cast<max_t>(num);
}

inline void
fflush(const fd_t &handle)
{
  (void)__fflush(handle);
}

inline __attribute__((always_inline)) void
fput(const char *__restrict s, usize len, const fd_t &handle)
{
  io::fwrite(s, len, handle);
}

inline __attribute__((always_inline)) void
fput(const char *__restrict s, const fd_t &handle)
{
  io::fwrite(s, micron::strlen(s), handle);
}

inline __attribute__((always_inline)) void
fput(const char s, const fd_t &handle)
{
  io::fwrite(&s, 1, handle);
}

inline __attribute__((always_inline)) void
wfput(const wchar_t *__restrict s, const fd_t &handle)
{
  io::fwrite(s, micron::wstrlen(s), handle);
}

inline __attribute__((always_inline)) void
unifput(const char32_t *__restrict s, const fd_t &handle)
{
  io::fwrite(s, micron::ustrlen(s), handle);
}

template<typename T>
inline __attribute__((always_inline)) auto
fget(T *__restrict s, const usize n, const fd_t &handle)
{
  return posix::read(handle.fd, s, n);      // was (s, n, handle.fd): pointer passed as fd, count as buffer
}

template<typename T>
inline __attribute__((always_inline)) auto
fget_byte(T *__restrict s, const fd_t &handle)      // equivalent to getchar
{
  return posix::read(handle.fd, s, 1);
}

// equivalent to fputs
inline __attribute__((always_inline)) void
put(const char *__restrict s, const fd_t &handle)
{
  for ( ; *s != 0x0; s++ ) io::fput(*s, handle.fd);
  //::fputc_unlocked(*s, fp);
}
};      // namespace io

};      // namespace micron
