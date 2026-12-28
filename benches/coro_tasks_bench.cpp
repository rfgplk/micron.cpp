//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../src/tasks/tasks.hpp"

#include "../src/io/echo.hpp"

namespace
{
namespace coro = micron::coro;
using micron::task;

u64
now(i32 clock)
{
  micron::timespec_t ts{};
  if ( micron::clock_gettime(clock, ts) != 0 ) __builtin_trap();
  return static_cast<u64>(ts.tv_sec) * 1000000000ull + static_cast<u64>(ts.tv_nsec);
}

struct timing {
  u64 elapsed;
  u64 cpu;
};

// NOTE: timing on one worker excludes startup and the handoff from the calling thread
timing
start()
{
  return { now(micron::clock_monotonic), now(micron::clock_thread_cputime_id) };
}

timing
finish(timing begin)
{
  const auto cpu = now(micron::clock_thread_cputime_id);
  return { now(micron::clock_monotonic) - begin.elapsed, cpu - begin.cpu };
}

task<u32>
next(u32 i)
{
  co_return i + 1;
}

enum class operation { direct, function, closure, local, fair, scheduled };

template<operation Op>
task<timing>
tasks(u32 n)
{
  u64 sum = 0;
  auto t = start();
  for ( u32 i = 0; i < n; ++i ) {
    u32 value = 0;
    if constexpr ( Op == operation::direct ) {
      value = co_await next(i);
    } else if constexpr ( Op == operation::function ) {
      co_await coro::fork(&value, next)(i);
      co_await coro::join;
    } else if constexpr ( Op == operation::closure ) {
      co_await coro::fork(&value, [i]() -> task<u32> { co_return i + 1; })();
      co_await coro::join;
    } else if constexpr ( Op == operation::scheduled ) {
      value = co_await coro::schedule(next(i));
    } else {
      if constexpr ( Op == operation::local )
        co_await coro::reschedule();
      else
        co_await coro::reschedule_fair();
      value = i + 1;
    }
    sum += value;
  }
  auto result = finish(t);
  if ( sum != u64(n) * (n + 1) / 2 ) __builtin_trap();
  co_return result;
}

task<timing>
routine(u32 n)
{
  auto r = coro::spin<u32>([n]() {
    for ( u32 i = 0; i < n; ++i ) coro::yield(i);
  });
  auto t = start();
  for ( u32 i = 0; i < n; ++i ) {
    auto *p = r.jump();
    if ( !p || *p != i ) __builtin_trap();
  }
  auto result = finish(t);
  if ( r.jump() ) __builtin_trap();
  co_return result;
}

enum class channel { sync, post, awaited, unbounded, bulk };

template<channel C>
task<timing>
channels(u32 n)
{
  using bounded = micron::conditional_t<C == channel::sync, micron::sync_channel<u32>, micron::async_channel<u32>>;
  micron::conditional_t<C == channel::unbounded, micron::unbounded_channel<u32>, bounded> ch;
  constexpr u32 width = C == channel::bulk ? 32 : 1;
  u32 src[width]{}, dst[width]{};
  for ( u32 i = 0; i < width; ++i ) src[i] = i;
  auto t = start();
  for ( u32 i = 0; i < n; i += width ) {
    if constexpr ( C == channel::bulk ) {
      src[0] = i;
      const auto wrote = co_await ch.push_bulk(src, width);
      const auto read = co_await ch.pull_bulk(dst, width);
      if ( wrote != width || read != width || dst[0] != i || dst[width - 1] != width - 1 ) __builtin_trap();
    } else if constexpr ( C == channel::awaited ) {
      const bool sent = co_await ch.push(i);
      const auto got = co_await ch.pull();
      if ( !sent || !got.ok || got.value != i ) __builtin_trap();
    } else if constexpr ( C == channel::sync ) {
      if ( !ch.try_push(i) || !ch.try_pull(dst[0]) || dst[0] != i ) __builtin_trap();
    } else {
      bool sent;
      if constexpr ( C == channel::post )
        sent = ch.post(i);
      else
        sent = ch.push(i);
      if ( !sent || ch.try_pull(dst[0]) != micron::chan_status::ok || dst[0] != i ) __builtin_trap();
    }
  }
  co_return finish(t);
}

void
report(const char *name, task<timing> (*fn)(u32), u32 n = 262144)
{
  coro::sync_wait(fn(n / 16));
  const auto t = coro::sync_wait(fn(n));
  micron::println(name, " ", n, " ", t.cpu, " ", t.elapsed);
}

}

int
main()
{
  coro::start_coroutine_runtime(1);
  micron::println("workload iterations worker_cpu_ns elapsed_ns");
  report("await", tasks<operation::direct>);
  report("fork_fn", tasks<operation::function>);
  report("fork_capture", tasks<operation::closure>);
  report("reschedule", tasks<operation::local>);
  report("reschedule_fair", tasks<operation::fair>);
  report("schedule_await", tasks<operation::scheduled>, 32768);
  report("jump_yield", routine);
  report("sync_pair", channels<channel::sync>);
  report("async_pair", channels<channel::post>);
  report("async_await_pair", channels<channel::awaited>);
  report("unbounded_pair", channels<channel::unbounded>);
  report("bulk32_pair", channels<channel::bulk>);
  coro::stop_coroutine_runtime();
  return 0;
}
