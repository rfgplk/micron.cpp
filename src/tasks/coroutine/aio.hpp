//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once


#include "cl_sched.hpp"
#include "../../bsd/io/sys.hpp"
#include "../../bsd/sys/stat.hpp"

namespace micron::coro::io
{
struct timeout { u64 ns; };
inline constexpr timeout after(u64 ns) noexcept { return { ns }; }

inline u64
__now()
{
  timespec_t t{};
  micron::clock_gettime(clock_monotonic, t);
  return static_cast<u64>(t.tv_sec) * 1000000000ULL + static_cast<u64>(t.tv_nsec);
}

inline i32
__operation_result(i64 result) noexcept
{
  if ( result > __INT32_MAX__ || result < -__INT32_MAX__ - 1 ) return -error::overflow;
  return static_cast<i32>(result);
}

// A pending readiness check yields to the scheduler's timer queue. No kernel
// event contains a pointer into a frame that could be destroyed on cancellation.
template<class Fn> struct [[nodiscard]] operation {
  Fn fn;
  int fd = -1;
  i16 mask = 0;
  u64 limit = ~0ULL;
  task<i32> pending{};

  task<i32> run(cancellation_token token)
  {
    if ( token.cancelled() ) co_return -error::operation_canceled;
    if ( !mask ) co_return __operation_result(fn(0));
    __io_wait waiter(fd, mask);
    const u64 start = __now();
    for ( ;; ) {
      if ( token.cancelled() || (__global_engine && __global_engine->cancel_io.get(memory_order_acquire)) )
        co_return -error::operation_canceled;
      const int events = waiter.ready();
      if ( events < 0 && events != -error::interrupted ) co_return events;
      if ( events > 0 ) {
        // NOTE: another reader or writer may have consumed the readiness notification
        const i32 result = __operation_result(fn(events));
        if ( result != -error::would_block && result != -error::interrupted ) co_return result;
      }
      const u64 elapsed = __now() - start;
      if ( elapsed >= limit ) co_return -error::timed_out;
      if ( __global_engine == nullptr ) co_return -error::would_block;
      // Readiness wakes immediately. Bound the interval between cancellation
      // checks even when the descriptor remains silent or closes elsewhere.
      const u64 interval = token ? 20000000 : 100000000;
      auto wait = sleep_for(limit - elapsed < interval ? limit - elapsed : interval);
      wait.__node.__io = &waiter;
      co_await wait;
    }
  }

  bool await_ready() const noexcept { return false; }
  template<class P>
  std::coroutine_handle<> await_suspend(std::coroutine_handle<P> caller)
  {
    pending = run(cancellation_token(caller.promise().__cancel));
    if ( !pending.valid() ) return caller;
    pending.handle().promise().__cont = caller;
    return pending.handle();
  }
  i32 await_resume() { return pending.valid() ? pending.result() : -error::out_of_memory; }
};

template<class Fn>
inline operation<Fn>
operator|(operation<Fn> op, timeout t)
{
  op.limit = t.ns;
  return op;
}

struct iovec { void *base; usize len; };
static_assert(sizeof(iovec) == 2 * sizeof(void *) && __builtin_offsetof(iovec, len) == sizeof(void *));

inline auto
poll(int fd, u32 mask)
{
  // NOTE: even an empty mask must wait for an error or hangup
  return operation{ [](int e) { return e; }, fd, static_cast<i16>(mask | posix::poll_error | posix::poll_hangup) };
}

inline auto nop() { return operation{ [](int) { return 0; } }; }

inline auto
read(int fd, void *buf, u32 n, u64 off = ~0ULL)
{
  return operation{ [=](int) { return off == ~0ULL ? micron::syscall(SYS_read, fd, buf, n) : micron::syscall(SYS_pread, fd, buf, n, 0, off); }, fd, static_cast<i16>(n && off == ~0ULL ? posix::poll_in : 0) };
}

inline auto
readv(int fd, const iovec *buf, u32 n, u64 off = ~0ULL)
{
  return operation{ [=](int) { return off == ~0ULL ? micron::syscall(SYS_readv, fd, buf, n) : micron::syscall(SYS_preadv, fd, buf, n, 0, off); }, fd, static_cast<i16>(n && off == ~0ULL ? posix::poll_in : 0) };
}

inline auto
write(int fd, const void *buf, u32 n, u64 off = ~0ULL)
{
  return operation{ [=](int) { return off == ~0ULL ? micron::syscall(SYS_write, fd, buf, n) : micron::syscall(SYS_pwrite, fd, buf, n, 0, off); }, fd, static_cast<i16>(n && off == ~0ULL ? posix::poll_out : 0) };
}

inline auto
writev(int fd, const iovec *buf, u32 n, u64 off = ~0ULL)
{
  return operation{ [=](int) { return off == ~0ULL ? micron::syscall(SYS_writev, fd, buf, n) : micron::syscall(SYS_pwritev, fd, buf, n, 0, off); }, fd, static_cast<i16>(n && off == ~0ULL ? posix::poll_out : 0) };
}

inline auto
openat(int dir, const char *path, u32 flags, u32 mode = 0)
{
  return operation{ [=](int) { return micron::syscall(SYS_openat, dir, path, flags, mode); } };
}

inline auto
close(int fd)
{
  return operation{ [=](int) { return micron::syscall(SYS_close, fd); } };
}

inline auto
ftruncate(int fd, u64 len)
{
  return operation{ [=](int) { return micron::syscall(SYS_ftruncate, fd, 0, len); } };
}

inline auto
fstatat(int dir, const char *path, posix::stat_t *st, int flags = 0)
{
  return operation{ [=](int) { return micron::syscall(SYS_fstatat, dir, path, st, flags); } };
}

inline auto
mkdirat(int dir, const char *path, u32 mode)
{
  return operation{ [=](int) { return micron::syscall(SYS_mkdirat, dir, path, mode); } };
}

inline auto
unlinkat(int dir, const char *path, int flags = 0)
{
  return operation{ [=](int) { return micron::syscall(SYS_unlinkat, dir, path, flags); } };
}

inline auto
symlinkat(const char *target, int dir, const char *path)
{
  return operation{ [=](int) { return micron::syscall(SYS_symlinkat, target, dir, path); } };
}

inline auto
linkat(int a, const char *src, int b, const char *dst, int flags = 0)
{
  return operation{ [=](int) { return micron::syscall(SYS_linkat, a, src, b, dst, flags); } };
}

inline auto
accept(int fd, void *addr = nullptr, u32 *len = nullptr, int flags = 0)
{
  return operation{ [=](int) { return micron::syscall(SYS_paccept, fd, addr, len, nullptr, flags); }, fd, static_cast<i16>(posix::poll_in) };
}

inline auto
connect(int fd, const void *addr, u32 len)
{
  return operation{ [=](int) { return micron::syscall(SYS_connect, fd, addr, len); } };
}

inline auto
shutdown(int fd, int how)
{
  return operation{ [=](int) { return micron::syscall(SYS_shutdown, fd, how); } };
}

inline constexpr u32 __msg_dontwait = 0x0080u;
inline constexpr u32 __msg_waitall = 0x0040u;

inline auto
send(int fd, const void *buf, u32 n, u32 flags = 0)
{
  return operation{ [=](int) { return micron::syscall(SYS_sendto, fd, buf, n, flags | __msg_dontwait, nullptr, 0); }, fd,
                    static_cast<i16>((flags & __msg_dontwait) ? 0 : posix::poll_out) };
}

inline auto
recv(int fd, void *buf, u32 n, u32 flags = 0)
{
  const u32 mode = (flags & __msg_waitall) ? flags : flags | __msg_dontwait;
  return operation{ [=](int) { return micron::syscall(SYS_recvfrom, fd, buf, n, mode, nullptr, nullptr); }, fd,
                    static_cast<i16>((flags & __msg_dontwait) ? 0 : posix::poll_in) };
}

inline auto
renameat(int a, const char *src, int b, const char *dst, int flags = 0)
{
  return operation{ [=](int) { return flags ? -error::op_not_supported : micron::syscall(SYS_renameat, a, src, b, dst); } };
}

inline auto
fsync(int fd, bool data = false)
{
  return operation{ [=](int) { return micron::syscall(data ? SYS_fdatasync : SYS_fsync, fd); } };
}

inline auto
fallocate(int fd, int mode, u64 off, u64 len)
{
  return operation{ [=](int) {
    if ( off > __INT64_MAX__ || len > __INT64_MAX__ ) return -error::invalid_arg;
    return posix::fallocate(fd, mode, static_cast<posix::off64_t>(off), static_cast<posix::off64_t>(len));
  } };
}

inline auto
fadvise(int fd, u64 off, u32 len, int advice)
{
  return operation{ [=](int) {
    if ( off > __INT64_MAX__ ) return -error::invalid_arg;
    return posix::fadvise(fd, static_cast<posix::off_t>(off), len, advice);
  } };
}

}      // namespace micron::coro::io
