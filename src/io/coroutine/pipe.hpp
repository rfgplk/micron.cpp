//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once


#include "../pipe.hpp"
#include "__acore.hpp"

// ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
// coroio pipes + raw fds

namespace micron
{
namespace io
{
namespace coro
{

struct fd_io {
  i32 fd = -1;
  i32 __nb = __impl::__nb_unknown;      // O_NONBLOCK probe

  [[nodiscard]] micron::task<max_t>
  read_some(void *p, usize n)
  {
    if ( fd < 0 ) [[unlikely]]
      co_return -error::bad_file_number;
    if ( n > __impl::__chunk_cap ) n = __impl::__chunk_cap;
    max_t r = co_await __impl::__read_once(fd, p, n, static_cast<u64>(-1), __nb);
    co_return r;
  }

  [[nodiscard]] micron::task<max_t>
  write_some(const void *p, usize n)
  {
    if ( fd < 0 ) [[unlikely]]
      co_return -error::bad_file_number;
    if ( n > __impl::__chunk_cap ) n = __impl::__chunk_cap;
    max_t w = co_await __impl::__write_once(fd, p, n, static_cast<u64>(-1), __nb);
    co_return w;
  }

  [[nodiscard]] micron::task<max_t>
  read(void *p, usize n)
  {
    if ( fd < 0 ) [[unlikely]]
      co_return -error::bad_file_number;
    max_t r = co_await __impl::__read_full(fd, p, n, static_cast<u64>(-1));
    co_return r;
  }

  [[nodiscard]] micron::task<max_t>
  write(const void *p, usize n)
  {
    if ( fd < 0 ) [[unlikely]]
      co_return -error::bad_file_number;
    max_t w = co_await __impl::__write_full(fd, p, n, static_cast<u64>(-1));
    co_return w;
  }
};

[[nodiscard]] inline micron::task<max_t>
read_some(i32 fd, void *p, usize n)
{
  fd_io io{ fd };
  max_t r = co_await io.read_some(p, n);
  co_return r;
}

[[nodiscard]] inline micron::task<max_t>
read_some(upipe &p, void *dst, usize n)
{
  if ( !p.read_open() ) co_return -error::bad_file_number;
  if ( n && p.buffered() ) co_return static_cast<max_t>(p.read_bytes(static_cast<byte *>(dst), 1).bytes);
  fd_io io{ static_cast<i32>(p.read_fd()) };
  max_t r = co_await io.read_some(dst, n);
  co_return r;
}

[[nodiscard]] inline micron::task<max_t>
write_all(i32 fd, const void *p, usize n)
{
  fd_io io{ fd };
  max_t w = co_await io.write(p, n);
  co_return w;
}

[[nodiscard]] inline micron::task<max_t>
write_all(upipe &p, const void *src, usize n)
{
  if ( !p.write_open() ) co_return -error::bad_file_number;
  fd_io io{ static_cast<i32>(p.write_fd()) };
  max_t w = co_await io.write(src, n);
  co_return w;
}

template<is_string S>
[[nodiscard]] micron::task<max_t>
write_all(upipe &p, const S &s)
{
  if ( !p.write_open() ) co_return -error::bad_file_number;
  fd_io io{ static_cast<i32>(p.write_fd()) };
  max_t w = co_await io.write(s.c_str(), s.size() * sizeof(typename S::value_type));
  co_return w;
}

namespace __impl
{

template<chunk_fn Fn>
[[nodiscard]] micron::task<max_t>
__each_chunk_fd(i32 fd, Fn fn, usize chunk_sz)
{
  if ( fd < 0 ) co_return -error::bad_file_number;
  if ( !chunk_sz ) chunk_sz = 4096;
  if ( chunk_sz > __chunk_cap ) chunk_sz = __chunk_cap;
  micron::buffer win(chunk_sz);
  max_t total = 0;
  i32 nb = __nb_unknown;
  u32 spun = 0;
  for ( ;; ) {
    i32 r = co_await micron::coro::io::read(fd, win.data(), static_cast<u32>(chunk_sz));
    if ( r < 0 ) [[unlikely]] {
      if ( r == -4 /*EINTR*/ ) continue;
      const i32 a = co_await __retry_after(r, fd, micron::posix::poll_in, nb, spun);
      if ( a == 0 ) continue;
      co_return static_cast<max_t>(a);
    }
    if ( r == 0 ) break;
    fn(reinterpret_cast<const byte *>(win.data()), static_cast<usize>(r));
    total += r;
    spun = 0;
  }
  co_return total;
}

template<producer_fn Fn>
[[nodiscard]] micron::task<max_t>
__write_with_fd(i32 fd, Fn fn, usize chunk_sz)
{
  if ( fd < 0 ) co_return -error::bad_file_number;
  if ( !chunk_sz ) chunk_sz = 4096;
  if ( chunk_sz > __chunk_cap ) chunk_sz = __chunk_cap;
  micron::buffer win(chunk_sz);
  max_t total = 0;
  for ( ;; ) {
    usize n = fn(reinterpret_cast<byte *>(win.data()), chunk_sz);
    if ( n == 0 ) break;
    if ( n > chunk_sz ) [[unlikely]]
      co_return -error::invalid_arg;
    max_t w = co_await __write_full(fd, win.data(), n, static_cast<u64>(-1));
    if ( w < 0 ) [[unlikely]]
      co_return w;
    if ( static_cast<usize>(w) != n ) [[unlikely]]
      co_return -error::io_error;
    total += w;
  }
  co_return total;
}

};      // namespace __impl

template<chunk_fn Fn>
[[nodiscard]] micron::task<max_t>
each_chunk(upipe &p, Fn fn, usize chunk_sz = 4096)
{
  const bool pending = p.buffered();
  if ( pending ) {
    byte c{};
    p.read_bytes(&c, 1);
    fn(static_cast<const byte *>(&c), 1);
  }
  max_t r = co_await __impl::__each_chunk_fd(static_cast<i32>(p.read_fd()), micron::move(fn), chunk_sz);
  co_return pending && r >= 0 ? r + 1 : r;
}

template<producer_fn Fn>
[[nodiscard]] micron::task<max_t>
write_with(upipe &p, Fn fn, usize chunk_sz = 4096)
{
  max_t r = co_await __impl::__write_with_fd(static_cast<i32>(p.write_fd()), micron::move(fn), chunk_sz);
  co_return r;
}

[[nodiscard]] inline micron::task<max_t>
splice(i32 in_fd, i32 out_fd, usize n)
{
  byte buffer[8192];
  usize moved = 0;
  while ( moved < n ) {
    const u32 want = static_cast<u32>(n - moved < sizeof(buffer) ? n - moved : sizeof(buffer));
    const i32 count = co_await micron::coro::io::read(in_fd, buffer, want);
    if ( count == -error::interrupted || count == -error::try_again ) continue;
    if ( count <= 0 ) co_return moved ? static_cast<max_t>(moved) : count;
    for ( i32 off = 0; off < count; ) {
      const i32 r = co_await micron::coro::io::write(out_fd, buffer + off, static_cast<u32>(count - off));
      if ( r == -error::interrupted || r == -error::try_again ) continue;
      if ( r <= 0 ) co_return moved ? static_cast<max_t>(moved) : r;
      off += r;
      moved += static_cast<usize>(r);
    }
  }
  co_return static_cast<max_t>(moved);
}

};      // namespace coro
};      // namespace io
};      // namespace micron
