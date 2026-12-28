//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/tasks/tasks.hpp"

#include "../snowball/snowball.hpp"

namespace co = micron::coro;
namespace io = micron::coro::io;
namespace px = micron::posix;

static micron::task<i32>
check_limits()
{
  constexpr i64 limit = __INT32_MAX__;
  const i32 largest = co_await io::operation{ [](int) -> i64 { return limit; } };
  const i32 smallest = co_await io::operation{ [](int) -> i64 { return -limit - 1; } };
  if ( largest != limit || smallest != -limit - 1 ) co_return -1;
  const i32 over = co_await io::operation{ [](int) -> i64 { return limit + 1; } };
  const i32 under = co_await io::operation{ [](int) -> i64 { return -limit - 2; } };
  if ( over != -micron::error::overflow || under != -micron::error::overflow ) co_return -2;

  constexpr u64 too_large = u64{ 1 } << 63;
  const i32 off = co_await io::fallocate(-1, 0, too_large, 1);
  const i32 len = co_await io::fallocate(-1, 0, 0, too_large);
  const i32 advise = co_await io::fadvise(-1, too_large, 0, 0);
  if ( off != -micron::error::invalid_arg || len != -micron::error::invalid_arg || advise != -micron::error::invalid_arg ) co_return -3;
  co_return 0;
}

static micron::task<i32>
check_socket(int stream, int peer)
{
  u32 value = 0;
  constexpr u32 dontwait = 0x0080;
  const i32 empty = co_await (io::recv(stream, &value, sizeof(value), dontwait) | io::after(2000000));
  if ( empty != -micron::error::would_block ) co_return -1;
  const u32 message = 0x95ace00d;
  const i32 sent = co_await io::send(peer, &message, sizeof(message), dontwait);
  if ( sent != sizeof(message) ) co_return -2;

  auto wide = io::operation{ [](int) -> i64 { return i64{ 1 } << 32; }, stream, static_cast<i16>(px::poll_in) };
  const i32 over = co_await (micron::move(wide) | io::after(1000000000));
  if ( over != -micron::error::overflow ) co_return -5;

  // NOTE: readiness is advisory and a transient failure must leave the original deadline intact
  u32 calls = 0;
  auto stale = io::operation{ [&](int) { return calls++ == 0 ? -micron::error::would_block : 19; }, stream, static_cast<i16>(px::poll_in) };
  const i32 result = co_await (micron::move(stale) | io::after(1000000000));
  if ( result != 19 || calls != 2 ) co_return -3;

  const i32 received = co_await (io::recv(stream, &value, sizeof(value)) | io::after(1000000000));
  if ( received != sizeof(value) || value != message ) co_return -4;
  co_return 0;
}

int
main()
{
  {
    co::__io_wait waiter(19, px::poll_read_normal);
    sb::require(co::io_pending() == 1);
    px::kevent_t event{};
    event.ident = 19;
    event.filter = px::evfilt_read;
    sb::require(waiter.matches(&event, 1));
    event.filter = px::evfilt_write;
    sb::require(!waiter.matches(&event, 1));
    event.filter = px::evfilt_read;
    event.ident = 18;
    sb::require(!waiter.matches(&event, 1));
    co::__io_wait invalid(-1, px::poll_out);
    sb::require(co::io_pending() == 2 && invalid.ready() == -micron::error::bad_file_number);
  }
  sb::require(co::io_pending() == 0);

  int pair[2];
  sb::require(micron::syscall(SYS_socketpair, 1, 1, 0, pair) == 0);
  co::start_coroutine_runtime(1);
  sb::require(co::sync_wait(check_limits()) == 0);
  sb::require(co::sync_wait(check_socket(pair[0], pair[1])) == 0);
  sb::require(co::io_pending() == 0);
  co::stop_coroutine_runtime();
  micron::syscall(SYS_close, pair[0]);
  micron::syscall(SYS_close, pair[1]);
  return 1;
}
