//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../types.hpp"

#include "../linux/sys/ioctl.hpp"      // posix::isatty (buffering-mode detection)
#include "os/iosys.hpp"

#include "stream.hpp"

#include "../attributes.hpp"
#include "../mutex/locks/guard_lock.hpp"

namespace micron
{

constexpr static const int stdin_fileno = 0;
constexpr static const int stdout_fileno = 1;
constexpr static const int stderr_fileno = 2;

namespace io
{

constexpr char __global_buffer_flush = '\n';
constexpr int __global_buffer_size = 4096;
constexpr int __global_buffer_chunk = 1024;

// inline so we don't collide with multiple TUs
inline fd_t stdin = posix::invalid_fd;
inline fd_t stdout = posix::invalid_fd;
inline fd_t stderr = posix::invalid_fd;

// TTY output is line buffered on \n by default
// non TTY (pipes/files) are fully buffered
inline bool __stdout_line_buffered = true;

// two std streams are now inline
// their buffers live in bss rather than in abcmalloc
// we want to keep stdio off our allocator, makes the whole stack more versatile and allows io without spinning up abcmalloc at all
// + improves startup speeds greatly
// NOTE: this change doesn't warrant an ABI bump
using __std_stream = micron::io::stream<__global_buffer_size, __global_buffer_chunk, true>;

inline constinit __std_stream __global_buffer_stdout_store;
inline constinit __std_stream __global_buffer_stderr_store;

// these must be constinit to prevent clobbering with the default ctor
inline constinit __std_stream *__global_buffer_stdout = nullptr;
inline constinit __std_stream *__global_buffer_stderr = nullptr;

inline constinit micron::mutex __stdout_mutex;
inline constinit micron::mutex __stderr_mutex;

inline max_t
__drain_std(__std_stream &buffer, fd_t handle) noexcept
{
  while ( !buffer.empty() ) {
    const max_t n = buffer.drain_to(handle);
    if ( n <= 0 ) return n < 0 ? n : -error::io_error;
  }
  return 0;
}

inline max_t
__fflush(const fd_t &handle)
{
  if ( handle.invalid() ) return -error::bad_file_number;
  if ( handle == stdout && __global_buffer_stdout ) {
    micron::lock_guard guard(__stdout_mutex);
    return __drain_std(*__global_buffer_stdout, handle);
  }
  if ( handle == stderr && __global_buffer_stderr ) {
    micron::lock_guard guard(__stderr_mutex);
    return __drain_std(*__global_buffer_stderr, handle);
  }
  return 0;
}

inline i32
__verify_open(void)
{
  if ( micron::posix::fcntl(0, posix::f_getfl) < 0 ) return -1;
  if ( micron::posix::fcntl(1, posix::f_getfl) < 0 ) return -2;
  if ( micron::posix::fcntl(2, posix::f_getfl) < 0 ) return -3;
  return 0;
}

inline bool
__load_stdfd(void)
{
  auto probe = [](i32 fd) {
    max_t r;
    do r = posix::fcntl(fd, posix::f_getfl);
    while ( r == -error::interrupted );
    return r < 0 ? posix::invalid_fd : fd_t{ fd };
  };
  stdin = probe(stdin_fileno);
  stdout = probe(stdout_fileno);
  stderr = probe(stderr_fileno);
  __stdout_line_buffered = stdout.open() && micron::posix::isatty(stdout_fileno);
  return stdin.open() && stdout.open() && stderr.open();
}

inline void
__close_stdin(void)
{
  if ( !stdin.open() or stdin.has_error() ) return;
  micron::posix::close(stdin.fd);
  stdin.reset();
}

inline void
__close_stdout(void)
{
  if ( !stdout.open() or stdout.has_error() ) return;
  micron::lock_guard guard(__stdout_mutex);
  if ( __global_buffer_stdout ) {
    __drain_std(*__global_buffer_stdout, stdout);
    __global_buffer_stdout->clear();
  }
  micron::posix::close(stdout.fd);
  stdout.reset();
}

inline void
__close_stderr(void)
{
  if ( !stderr.open() or stderr.has_error() ) return;
  micron::lock_guard guard(__stderr_mutex);
  if ( __global_buffer_stderr ) {
    __drain_std(*__global_buffer_stderr, stderr);
    __global_buffer_stderr->clear();
  }
  micron::posix::close(stderr.fd);
  stderr.reset();
}

// The CRT uses weak undefined references, so retained inline definitions work in either link order.
extern "C" [[gnu::used, gnu::retain]] inline void
__boot_io_buffers(void)
{
  if ( __global_buffer_stdout && __global_buffer_stderr ) return;
  __load_stdfd();
  if ( !__global_buffer_stdout ) __global_buffer_stdout = &__global_buffer_stdout_store;
  if ( !__global_buffer_stderr ) __global_buffer_stderr = &__global_buffer_stderr_store;
}

extern "C" [[gnu::used, gnu::retain]] inline void
__shutdown_io_buffers(void)
{
  __fflush(stdout);
  __fflush(stderr);
}

// hosted init via .init_array (gconstructor_ is empty in freestanding builds)
inline void gconstructor_
__init_io_buffer(void)
{
  __boot_io_buffers();
}

inline void gdestructor_
__flush_io_buffer(void)
{
  __shutdown_io_buffers();
}

#ifdef __COMPILED_WITH_GLIBC
inline void
__closeall_default(void)
{
  __close_stdout();
  __close_stdin();
  __close_stderr();
}
#else
inline void
__closeall_default(void)
{
}
#endif

};      // namespace io
};      // namespace micron
