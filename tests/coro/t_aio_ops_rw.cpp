//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/tasks/tasks.hpp"

#include "../../src/bsd/sys/signal.hpp"
#include "../snowball/snowball.hpp"

// data-path op correctness: offsets, scatter-gather, partial transfers, EOF,
// errno passthrough, EINTR storms

namespace coro = micron::coro;
static int FAILS = 0;

static constexpr const char *DIR = "/tmp/micron_aio_rw";

static void
mkpath(char *out, const char *name)
{
  usize k = 0;
  for ( const char *p = DIR; *p; p++ ) out[k++] = *p;
  out[k++] = '/';
  for ( const char *p = name; *p; p++ ) out[k++] = *p;
  out[k] = '\0';
}

static micron::task<i32>
positional_ops(const char *path)
{
  i32 fd = co_await coro::io::openat(-100, path, micron::posix::o_create | micron::posix::o_rdwr | micron::posix::o_trunc, 0644);
  if ( fd < 0 ) co_return fd;
  i32 w1 = co_await coro::io::write(fd, "AB", 2, 0);
  i32 w2 = co_await coro::io::write(fd, "CD", 2, 2);
  if ( w1 != 2 || w2 != 2 ) co_return -1000;
  char back[8] = {};
  i32 r = co_await coro::io::read(fd, back, 4, 0);
  if ( r != 4 ) co_return -1001;
  if ( back[0] != 'A' || back[1] != 'B' || back[2] != 'C' || back[3] != 'D' ) co_return -1002;
  co_await coro::io::close(fd);
  co_return 0;
}

static micron::task<i32>
cursor_ops(const char *path)
{
  i32 fd = co_await coro::io::openat(-100, path, micron::posix::o_create | micron::posix::o_rdwr | micron::posix::o_trunc, 0644);
  if ( fd < 0 ) co_return fd;
  // off == -1: use + advance the kernel file position
  i32 w1 = co_await coro::io::write(fd, "12", 2);
  i32 w2 = co_await coro::io::write(fd, "34", 2);
  if ( w1 != 2 || w2 != 2 ) co_return -1100;
  char back[8] = {};
  i32 r = co_await coro::io::read(fd, back, 4, 0);
  if ( r != 4 || back[0] != '1' || back[3] != '4' ) co_return -1101;
  co_await coro::io::close(fd);
  co_return 0;
}

static micron::task<i32>
vectored_ops(const char *path)
{
  i32 fd = co_await coro::io::openat(-100, path, micron::posix::o_create | micron::posix::o_rdwr | micron::posix::o_trunc, 0644);
  if ( fd < 0 ) co_return fd;
  static char a[7], b[4096], c[13];
  for ( usize i = 0; i < sizeof(a); ++i ) a[i] = static_cast<char>('a' + i);
  for ( usize i = 0; i < sizeof(b); ++i ) b[i] = static_cast<char>(i * 7u);
  for ( usize i = 0; i < sizeof(c); ++i ) c[i] = static_cast<char>('A' + i);
  micron::coro::io::iovec iov[3] = { { a, sizeof(a) }, { b, sizeof(b) }, { c, sizeof(c) } };
  constexpr u32 total = 7 + 4096 + 13;
  i32 w = co_await coro::io::writev(fd, iov, 3, 0);
  if ( w != static_cast<i32>(total) ) co_return -1200;
  // contiguous readback equals concatenation
  static char flat[total];
  i32 r = co_await coro::io::read(fd, flat, total, 0);
  if ( r != static_cast<i32>(total) ) co_return -1201;
  for ( usize i = 0; i < sizeof(a); ++i )
    if ( flat[i] != a[i] ) co_return -1202;
  for ( usize i = 0; i < sizeof(b); ++i )
    if ( flat[7 + i] != b[i] ) co_return -1203;
  for ( usize i = 0; i < sizeof(c); ++i )
    if ( flat[7 + 4096 + i] != c[i] ) co_return -1204;
  // scatter readback reassembles byte-identically
  static char a2[7], b2[4096], c2[13];
  micron::coro::io::iovec iov2[3] = { { a2, sizeof(a2) }, { b2, sizeof(b2) }, { c2, sizeof(c2) } };
  i32 r2 = co_await coro::io::readv(fd, iov2, 3, 0);
  if ( r2 != static_cast<i32>(total) ) co_return -1205;
  for ( usize i = 0; i < sizeof(a); ++i )
    if ( a2[i] != a[i] ) co_return -1206;
  for ( usize i = 0; i < sizeof(b); ++i )
    if ( b2[i] != b[i] ) co_return -1207;
  for ( usize i = 0; i < sizeof(c); ++i )
    if ( c2[i] != c[i] ) co_return -1208;
  co_await coro::io::close(fd);
  co_return 0;
}

// 1 MiB through a default pipe: writer loops short writes, reader drains
static micron::atomic_token<u64> g_pipe_sum_w{ 0 };
static micron::atomic_token<u64> g_pipe_sum_r{ 0 };

static micron::task<i32>
pipe_writer(i32 wfd, u32 total)
{
  static char blk[8192];
  for ( usize i = 0; i < sizeof(blk); ++i ) blk[i] = static_cast<char>(i * 13u);
  u32 sent = 0;
  while ( sent < total ) {
    u32 want = total - sent;
    if ( want > sizeof(blk) ) want = sizeof(blk);
    i32 w = co_await coro::io::write(wfd, blk, want);
    if ( w <= 0 ) co_return -1300;
    for ( i32 i = 0; i < w; ++i ) g_pipe_sum_w.fetch_add(static_cast<u8>(blk[i]), micron::memory_order_relaxed);
    sent += static_cast<u32>(w);
  }
  co_await coro::io::close(wfd);
  co_return static_cast<i32>(sent);
}

static micron::task<i32>
pipe_reader(i32 rfd)
{
  static char blk[8192];
  u32 got = 0;
  for ( ;; ) {
    i32 r = co_await coro::io::read(rfd, blk, sizeof(blk));
    if ( r < 0 ) co_return -1301;
    if ( r == 0 ) break;      // writer closed: EOF
    for ( i32 i = 0; i < r; ++i ) g_pipe_sum_r.fetch_add(static_cast<u8>(blk[i]), micron::memory_order_relaxed);
    got += static_cast<u32>(r);
  }
  co_await coro::io::close(rfd);
  co_return static_cast<i32>(got);
}

static micron::task<i32>
short_and_eof(const char *path)
{
  i32 fd = co_await coro::io::openat(-100, path, micron::posix::o_create | micron::posix::o_rdwr | micron::posix::o_trunc, 0644);
  if ( fd < 0 ) co_return fd;
  static char hundred[100];
  for ( usize i = 0; i < sizeof(hundred); ++i ) hundred[i] = static_cast<char>(i);
  i32 w = co_await coro::io::write(fd, hundred, sizeof(hundred), 0);
  if ( w != 100 ) co_return -1400;
  static char big[8192];
  i32 r = co_await coro::io::read(fd, big, sizeof(big), 0);      // short read: only 100 exist
  if ( r != 100 ) co_return -1401;
  i32 z = co_await coro::io::read(fd, big, sizeof(big), 100);      // at EOF
  if ( z != 0 ) co_return -1402;
  co_await coro::io::close(fd);
  co_return 0;
}

static micron::task<i32>
badfd_ops()
{
  static char b[8];
  i32 r = co_await coro::io::read(-1, b, sizeof(b), 0);
  if ( r != -9 ) co_return -1500;
  i32 w = co_await coro::io::write(-1, b, sizeof(b), 0);
  if ( w != -9 ) co_return -1501;
  i32 s = co_await coro::io::fsync(-1);
  if ( s != -9 ) co_return -1502;
  co_return 0;
}

static micron::task<i32>
pingpong(i32 rfd, i32 wfd, u32 rounds)
{
  for ( u32 i = 0; i < rounds; ++i ) {
    u32 v = i * 2654435761u;
    i32 w = co_await coro::io::write(wfd, &v, sizeof(v));
    if ( w != static_cast<i32>(sizeof(v)) ) co_return -1600;
    u32 back = 0;
    i32 r = co_await coro::io::read(rfd, &back, sizeof(back));
    if ( r != static_cast<i32>(sizeof(back)) || back != v ) co_return -1601;
  }
  co_return 0;
}

static micron::task<i32>
disjoint_read(i32 fd, u64 off, u32 seed)
{
  char buf[4096];      // frame-local: 16 of these run concurrently on shared workers
  i32 r = co_await coro::io::read(fd, buf, sizeof(buf), off);
  if ( r != static_cast<i32>(sizeof(buf)) ) co_return -2000;
  // stripe content: byte = (offset + i) * 131
  for ( usize i = 0; i < sizeof(buf); ++i )
    if ( buf[i] != static_cast<char>((off + i) * 131u) ) co_return -2001;
  (void)seed;
  co_return 0;
}

static void
alarm_noop(int)
{
}

int
main()
{
  sb::check_callback([]() { ++FAILS; });


  (void)micron::posix::mkdir(DIR, 0755);
  char p1[128], p2[128], p3[128], p4[128];
  mkpath(p1, "positional.dat");
  mkpath(p2, "cursor.dat");
  mkpath(p3, "vectored.dat");
  mkpath(p4, "short.dat");

  coro::start_coroutine_runtime(4);

  sb::test_case("explicit-offset positional writes compose");
  sb::check(coro::sync_wait(positional_ops(p1)) == 0);
  sb::end_test_case();

  sb::test_case("off=-1 advances the kernel cursor");
  sb::check(coro::sync_wait(cursor_ops(p2)) == 0);
  sb::end_test_case();

  sb::test_case("readv/writev 3-iov scatter-gather byte-identity");
  sb::check(coro::sync_wait(vectored_ops(p3)) == 0);
  sb::end_test_case();

  sb::test_case("1 MiB through a pipe: partial writes/reads, EOF on close");
  {
    int pfd[2];
    sb::require(micron::syscall(SYS_pipe2, pfd, 0) == 0);
    g_pipe_sum_w.store(0, micron::memory_order_relaxed);
    g_pipe_sum_r.store(0, micron::memory_order_relaxed);
    micron::futex_future<i32> fw = coro::schedule(pipe_writer(pfd[1], 1u << 20));
    micron::futex_future<i32> fr = coro::schedule(pipe_reader(pfd[0]));
    sb::check(fw.get() == static_cast<i32>(1u << 20));
    sb::check(fr.get() == static_cast<i32>(1u << 20));
    sb::check(g_pipe_sum_w.get(micron::memory_order_relaxed) == g_pipe_sum_r.get(micron::memory_order_relaxed));
  }
  sb::end_test_case();

  sb::test_case("short reads + 0-byte EOF");
  sb::check(coro::sync_wait(short_and_eof(p4)) == 0);
  sb::end_test_case();

  sb::test_case("widowed pipe read returns 0");
  {
    int pfd[2];
    sb::require(micron::syscall(SYS_pipe2, pfd, 0) == 0);
    micron::syscall(SYS_close, pfd[1]);
    i32 r = coro::sync_wait([](i32 rfd) -> micron::task<i32> {
      char b[8];
      i32 x = co_await coro::io::read(rfd, b, sizeof(b));
      co_return x;
    }(pfd[0]));
    sb::check(r == 0);
    micron::syscall(SYS_close, pfd[0]);
  }
  sb::end_test_case();

  sb::test_case("bad fd: exact -EBADF passthrough on read/write/fsync");
  sb::check(coro::sync_wait(badfd_ops()) == 0);
  sb::end_test_case();

  sb::test_case("EINTR storm: 1ms SIGALRM barrage during 256 roundtrips");
  {
    micron::posix::sigaction_t sa{};
    sa.sigaction_handler.sa_handler = &alarm_noop;
    micron::posix::sigaction_t old{};
    sb::require(micron::posix::sigaction(14 /*SIGALRM*/, sa, &old) == 0);

    struct itv {
      long isec, iusec, vsec, vusec;
    } timer{ 0, 1000, 0, 1000 };

    micron::syscall(SYS___setitimer50, 0 /*ITIMER_REAL*/, &timer, nullptr);
    int pfd[2];
    sb::require(micron::syscall(SYS_pipe2, pfd, 0) == 0);
    sb::check(coro::sync_wait(pingpong(pfd[0], pfd[1], 256)) == 0);
    itv off{ 0, 0, 0, 0 };
    micron::syscall(SYS___setitimer50, 0, &off, nullptr);
    micron::posix::sigaction(14, old, nullptr);
    micron::syscall(SYS_close, pfd[0]);
    micron::syscall(SYS_close, pfd[1]);
  }
  sb::end_test_case();

  sb::test_case("16 concurrent positional reads on ONE fd, disjoint stripes");
  {
    char shared_path[128];
    mkpath(shared_path, "shared.dat");
    long fd = micron::syscall(SYS_openat, -100, shared_path, micron::posix::o_create | micron::posix::o_rdwr | micron::posix::o_trunc, 0644);
    sb::require(fd >= 0);
    static char blk[65536];
    for ( usize i = 0; i < sizeof(blk); ++i ) blk[i] = static_cast<char>(i * 131u);
    sb::require(micron::syscall(SYS_write, fd, blk, sizeof(blk)) == static_cast<long>(sizeof(blk)));
    micron::futex_future<i32> futs[16];
    for ( u32 i = 0; i < 16; ++i ) futs[i] = coro::schedule(disjoint_read(static_cast<i32>(fd), i * 4096ull, i));
    for ( u32 i = 0; i < 16; ++i ) sb::check(futs[i].get() == 0);
    micron::syscall(SYS_close, fd);
  }
  sb::end_test_case();

  sb::check(coro::io_pending() == 0);
  coro::stop_coroutine_runtime();

  sb::require(FAILS == 0);
  sb::print("=== ALL AIO RW OP TESTS PASSED ===");
  return 1;
}
