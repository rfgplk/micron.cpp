//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_CORO_URING
#define MICRON_CORO_STATS

#include "../../src/tasks/tasks.hpp"

#include "../../src/linux/io/sys.hpp"
#include "../../src/linux/sys/fcntl.hpp"
#include "../../src/memory/cmemory/memcmp.hpp"

#include "../snowball/snowball.hpp"

namespace coro = micron::coro;
static int FAILS = 0;
alignas(64) static char blob[4096];

static i32
mkfile(const char *dir, bool direct = false)
{
  using namespace micron::posix;
  char path[96];
  usize k = 0;
  for ( const char *p = dir; *p; ++p ) path[k++] = *p;
  for ( const char *p = "/micron_aio_inline."; *p; ++p ) path[k++] = *p;
  for ( u32 pid = static_cast<u32>(micron::syscall(SYS_getpid)); pid; pid /= 10 ) path[k++] = static_cast<char>('0' + pid % 10);
  path[k] = '\0';
  i32 fd = static_cast<i32>(micron::syscall(SYS_openat, at_fdcwd, path, o_create | o_excl | o_rdwr, 0600));
  sb::require(fd >= 0);
  sb::require(micron::syscall(SYS_write, fd, blob, sizeof(blob)) == static_cast<long>(sizeof(blob)));
  sb::require(micron::syscall(SYS_fsync, fd) == 0);
  if ( direct ) {
    micron::syscall(SYS_close, fd);
    fd = static_cast<i32>(micron::syscall(SYS_openat, at_fdcwd, path, o_rdonly | o_direct, 0));
  }
  sb::require(micron::syscall(SYS_unlinkat, at_fdcwd, path, 0) == 0);
  return fd;
}

struct counts {
  u32 inlined = 0;
  u32 resumed = 0;
  u32 moved = 0;

  bool
  record(const coro::io::__uring_awaitable &op, long before)
  {
    const bool migrated = micron::syscall(SYS_gettid) != before;
    const u32 phase = op.__op.__st.get(micron::memory_order_acquire);
    if ( phase == coro::__io_st_resumed ) {
      ++resumed;
      if ( migrated ) ++moved;
      return true;
    }
    ++inlined;
    return !migrated && (phase == coro::__io_st_submitted || phase == coro::__io_st_done_early);
  }

  void
  check(u32 n) const
  {
    const auto st = coro::io_stats();
    sb::print("ops=", n, " inline=", st.inline_completions, " resumed=", resumed, " parks=", st.parks, " tid-moves=", moved);
    sb::check(inlined + resumed == n && st.inline_completions == inlined);
    sb::check(st.submits >= n && st.enters >= n && coro::io_pending() == 0);
  }
};

static micron::task<i32>
nop_burst(u32 n, counts &out)
{
  for ( u32 i = 0; i < n; ++i ) {
    auto op = coro::io::nop();
    const long tid = micron::syscall(SYS_gettid);
    const i32 r = co_await op;
    if ( r != 0 || !out.record(op, tid) ) co_return -1;
  }
  co_return 0;
}

static micron::task<i32>
read_burst(i32 fd, u32 n, counts &out, i32 writer = -1)
{
  char buf[sizeof(blob)];
  if ( writer < 0 && micron::posix::pread(fd, buf, sizeof(buf), 0) != static_cast<max_t>(sizeof(buf)) ) co_return -1;
  for ( u32 i = 0; i < n; ++i ) {
    if ( writer >= 0 && micron::syscall(SYS_write, writer, blob, sizeof(blob)) != static_cast<long>(sizeof(blob)) ) co_return -2;
    buf[0] = 1;
    auto op = coro::io::read(fd, buf, sizeof(buf), writer < 0 ? 0 : static_cast<u64>(-1));
    const long tid = micron::syscall(SYS_gettid);
    const i32 r = co_await op;
    if ( r != static_cast<i32>(sizeof(buf)) || !out.record(op, tid) || micron::memcmp<char>(buf, blob, sizeof(buf)) ) co_return -3;
  }
  co_return 0;
}

static micron::task<i32>
single_read(i32 fd, counts &out)
{
  alignas(4096) static char buf[sizeof(blob)];
  auto op = coro::io::read(fd, buf, sizeof(buf), 0);
  const long tid = micron::syscall(SYS_gettid);
  const i32 r = co_await op;
  if ( !out.record(op, tid) ) co_return -1;
  if ( r == static_cast<i32>(sizeof(buf)) && micron::memcmp<char>(buf, blob, sizeof(buf)) ) co_return -2;
  co_return r;
}

static void
check_ready(micron::task<i32> &&task, counts &out, u32 n, i32 expected = 0)
{
  // NOTE: a single worker excludes competing reapers and a bound token flushes staged submissions
  coro::start_coroutine_runtime(1);
  coro::__io_stats_reset();
#if defined(MICRON_CORO_STAGED_SUBMIT)
  coro::cancellation_source src;
  src.bind(task);
#endif
  sb::check(coro::sync_wait(micron::move(task)) == expected);
  out.check(n);
  const auto st = coro::io_stats();
  sb::check(st.inline_completions == n && st.submits == n && out.moved == 0);
  sb::check(st.parks == 0 && st.wakes == 0);
  coro::stop_coroutine_runtime();
}

static micron::task<i32>
mixed_batch(i32 fd, i32 rfd, i32 wfd, counts &out, micron::atomic_token<u64> &before)
{
  const i32 files = co_await read_burst(fd, 8, out);
  if ( files != 0 ) co_return files;
  const u32 cached = out.inlined;
  auto ready = read_burst(rfd, 8, out, wfd);
#if defined(MICRON_CORO_STAGED_SUBMIT)
  coro::cancellation_source src;
  src.bind(ready);
#endif
  const i32 pipes = co_await micron::move(ready);
  if ( pipes != 0 || out.inlined != cached + 8 ) co_return -4;

  u32 back = 0;
  auto op = coro::io::read(rfd, &back, sizeof(back));
  const long tid = micron::syscall(SYS_gettid);
  before.store(coro::io_stats().parks, micron::memory_order_release);
  const i32 r = co_await op;
  if ( r != static_cast<i32>(sizeof(back)) || back != 99 || !out.record(op, tid) || out.inlined != cached + 8 ) co_return -5;
  co_return 0;
}

int
main()
{
  sb::check_callback([]() { ++FAILS; });

  {
    micron::uring::ring probe;
    if ( int rc = probe.init(4); rc != 0 ) {
      sb::print("io_uring unavailable (rc=", rc, "); inline tests SKIPPED");
      return 1;
    }
  }

  for ( usize i = 0; i < sizeof(blob); ++i ) blob[i] = static_cast<char>(i * 131u);

  sb::test_case("all 1000 nops complete inline without parking");
  {
    counts out;
    check_ready(nop_burst(1000, out), out, 1000);
  }
  sb::end_test_case();

  sb::test_case("all 1000 prefilled 4K reads complete inline without parking");
  {
    int pfd[2];
    sb::require(micron::syscall(SYS_pipe2, pfd, 0) == 0);
    counts out;
    check_ready(read_burst(pfd[0], 1000, out, pfd[1]), out, 1000);
    micron::syscall(SYS_close, pfd[0]);
    micron::syscall(SYS_close, pfd[1]);
  }
  sb::end_test_case();

  sb::test_case("bad descriptor returns EBADF inline");
  {
    counts out;
    check_ready(single_read(-1, out), out, 1, -9);
  }
  sb::end_test_case();

  sb::test_case("four workers count both direct and early inline completions");
  {
    coro::start_coroutine_runtime(4);
    coro::__io_stats_reset();
    counts out;
    sb::check(coro::sync_wait(nop_burst(1000, out)) == 0);
    out.check(1000);
    coro::stop_coroutine_runtime();
  }
  sb::end_test_case();

  // NOTE: even warm files may go to io workers on tmpfs or ramfs
  static constexpr struct {
    const char *dir;
    u32 reps;
  } files[] = { { "/var/tmp", 1000 }, { "/tmp", 200 } };

  for ( auto [dir, n] : files ) {
    sb::test_case("warm 4K file reads stay on the submitting thread whenever inline");
    const i32 fd = mkfile(dir);
    coro::start_coroutine_runtime(4);
    coro::__io_stats_reset();
    counts out;
    sb::check(coro::sync_wait(read_burst(fd, n, out)) == 0);
    sb::print("warm reads in ", dir);
    out.check(n);
    coro::stop_coroutine_runtime();
    micron::syscall(SYS_close, fd);
    sb::end_test_case();
  }

  sb::test_case("direct read reports its actual completion path");
  {
    const i32 fd = mkfile("/var/tmp", true);
    if ( fd == -22 || fd == -95 ) {
      sb::skip("direct io unavailable");
    } else {
      sb::require(fd >= 0);
      coro::start_coroutine_runtime(1);
      coro::__io_stats_reset();
      counts out;
      const i32 r = coro::sync_wait(single_read(fd, out));
      if ( r == -22 || r == -95 )
        sb::skip("direct io unavailable");
      else
        sb::check(r == static_cast<i32>(sizeof(blob)));
      out.check(1);
      coro::stop_coroutine_runtime();
      micron::syscall(SYS_close, fd);
    }
  }
  sb::end_test_case();

  sb::test_case("cached and ready reads followed by a parked pipe read");
  {
    const i32 fd = mkfile("/var/tmp");
    int pfd[2];
    sb::require(micron::syscall(SYS_pipe2, pfd, 0) == 0);
    coro::start_coroutine_runtime(1);
    coro::__io_stats_reset();
    counts out;
    micron::atomic_token<u64> before{ ~0ull };
    auto fut = coro::schedule(mixed_batch(fd, pfd[0], pfd[1], out, before));
    bool parked = false;
    for ( u32 i = 0; i < 4000; ++i ) {
      const u64 base = before.get(micron::memory_order_acquire);
      if ( base != ~0ull && coro::io_pending() == 1 ) {
        if ( coro::__io.futex_ok.get(micron::memory_order_acquire) )
          parked = coro::io_stats().parks > base;
        else
          parked = coro::__io.watcher.get(micron::memory_order_acquire) == 0;
        if ( parked ) break;
      }
      micron::timespec_t ts{ 0, 1000000 };
      (void)micron::nanosleep(ts);
    }
    sb::check(parked);
    u32 value = 99;
    sb::require(micron::syscall(SYS_write, pfd[1], &value, sizeof(value)) == static_cast<long>(sizeof(value)));
    sb::check(fut.get() == 0);
    out.check(17);
    const auto st = coro::io_stats();
    sb::check(st.parks == st.wakes && out.moved == 0);
    coro::stop_coroutine_runtime();
    micron::syscall(SYS_close, fd);
    micron::syscall(SYS_close, pfd[0]);
    micron::syscall(SYS_close, pfd[1]);
  }
  sb::end_test_case();

  sb::require(FAILS == 0);
  sb::print("=== ALL AIO INLINE-COMPLETION TESTS PASSED ===");
  return 1;
}
