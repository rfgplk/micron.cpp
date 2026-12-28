//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/bits/__arch.hpp"

#if !defined(__micron_os_bsd) && !defined(MICRON_CORO_URING)
#define MICRON_CORO_URING
#endif

#include "../../src/tasks/tasks.hpp"

#include "../snowball/snowball.hpp"

namespace co = micron::coro;
namespace io = micron::coro::io;

static micron::task<void>
supply(int fd, u32 value)
{
  co_await co::sleep_for_ms(2);
  sb::require(micron::syscall(SYS_write, fd, &value, sizeof(value)) == static_cast<long>(sizeof(value)));
}

static micron::task<i32>
reuse(int input, int output)
{
  u32 value = 0;
  auto untimed = io::read(input, &value, sizeof(value));
  auto timed = io::read(input, &value, sizeof(value)) | io::after(1000000000);
  for ( u32 i = 1; i <= 16; ++i ) {
    co::detach(supply(output, i));
    i32 n;
    if ( i & 1 )
      n = co_await untimed;
    else
      n = co_await timed;
    if ( n != static_cast<i32>(sizeof(value)) || value != i ) co_return -1;
  }
  const i32 result = co_await (io::poll(input, 0) | io::after(2000000));
#if defined(__micron_os_bsd)
  if ( result != -micron::error::timed_out ) co_return -2;
#else
  if ( result != -micron::error::operation_canceled ) co_return -2;
#endif
  co_return 0;
}

static micron::task<i32>
silent(int fd, bool timed)
{
  u32 buffer = 0;
  if ( timed ) co_return co_await (io::read(fd, &buffer, sizeof(buffer)) | io::after(60000000000ull));
  co_return co_await io::read(fd, &buffer, sizeof(buffer));
}

int
main()
{
#if !defined(__micron_os_bsd)
  {
    micron::uring::ring probe;
    if ( probe.init(4) != 0 ) {
      sb::skip("io_uring unavailable");
      return 1;
    }
  }
#endif
  int fds[2];
  sb::require(micron::syscall(SYS_pipe2, fds, 0) == 0);
  co::start_coroutine_runtime(1);
  sb::require(co::sync_wait(reuse(fds[0], fds[1])) == 0);
  sb::require(co::io_pending() == 0);
  for ( bool timed : { false, true } ) {
    co::cancellation_source cancel;
    {
      auto task = silent(fds[0], timed);
      cancel.bind(task);
      task.handle().resume();
      sb::require(!task.done() && co::io_pending() == 1);
    }
    cancel.cancel();
    sb::require(co::io_pending() == 0);
  }
  sb::require(co::sync_wait(reuse(fds[0], fds[1])) == 0);
  co::stop_coroutine_runtime();
  sb::require(co::io_pending() == 0);
  micron::syscall(SYS_close, fds[0]);
  micron::syscall(SYS_close, fds[1]);
  sb::print("coroutine io reuse and abandonment passed");
  return 1;
}
