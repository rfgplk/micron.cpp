//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../src/io/console.hpp"
#include "../src/io/stdout.hpp"
#include "../src/queue.hpp"
#include "../src/queue/crossbeam.hpp"
#include "../src/queue/disruptor.hpp"
#include "../src/queue/iqueue.hpp"
#include "../src/queue/lambda_queue.hpp"

namespace
{

constexpr usize capacity = 1024;
constexpr usize rounds = 4096;

template<typename Q, bool Clear = false>
[[gnu::noinline]] u64
transfer()
{
  Q q;
  u64 sum = 0;
  for ( usize block = 0; block < rounds; ++block ) {
    for ( usize i = 0; i < capacity; ++i ) {
      const u64 v = block * capacity + i;
      if constexpr ( requires { q.push_bottom(v); } ) {
        if ( !q.push_bottom(v) ) __builtin_trap();
      } else if constexpr ( requires { q.last(); } && !requires { q.peek(sum); } ) {
        q.push(v);
      } else if ( !q.push(v) )
        __builtin_trap();
    }
    asm volatile("" : : "r"(&q) : "memory");
    if constexpr ( Clear ) {
      sum += q.size();
      q.clear();
    } else {
      for ( usize i = 0; i < capacity; ++i ) {
        u64 v;
        if constexpr ( requires { q.pop_bottom(v); } ) {
          if ( !q.pop_bottom(v) ) __builtin_trap();
        } else if constexpr ( requires { q.pop(v); } ) {
          if ( !q.pop(v) ) __builtin_trap();
        } else {
          v = q.last();
          q.pop();
        }
        sum += v;
      }
    }
    if ( !q.empty() ) __builtin_trap();
  }
  return sum;
}

[[gnu::noinline]] u64
batch()
{
  micron::conqueue<u64, capacity> q;
  u64 sum = 0;
  u64 data[capacity];
  for ( usize block = 0; block < rounds; ++block ) {
    for ( usize i = 0; i < capacity; ++i ) data[i] = block * capacity + i;
    if ( q.push_batch(data, capacity) != capacity ) __builtin_trap();
    asm volatile("" : : "r"(&q) : "memory");
    for ( usize i = 0; i < capacity; i += 64 )
      if ( q.pop_batch(data + i, 64) != 64 ) __builtin_trap();
    for ( u64 v : data ) sum += v;
  }
  return sum;
}

template<typename Q>
[[gnu::noinline]] u64
poll()
{
  Q full, empty;
  for ( usize i = 0; i < capacity; ++i )
    if ( !full.push(i) ) __builtin_trap();
  u64 count = 0;
  for ( usize i = 0; i < rounds * capacity; ++i ) {
    u64 v;
    if ( full.push(i) || empty.pop(v) ) __builtin_trap();
    ++count;
  }
  return count;
}

template<bool Clear, usize N = capacity>
[[gnu::noinline]] u64
tasks()
{
  micron::lambda_queue<N> q;
  u64 sum = 0;
  for ( usize block = 0; block < rounds; ++block ) {
    for ( usize i = 0; i < N; ++i ) q.push([&sum, v = block * N + i] { sum += v; });
    if constexpr ( Clear ) {
      sum += q.size();
      q.clear();
    } else {
      for ( usize i = 0; i < N; ++i ) q.execute();
    }
    if ( !q.empty() ) __builtin_trap();
  }
  return sum;
}

constexpr usize persistent_rounds = rounds / 16;

[[gnu::noinline]] u64
persistent()
{
  micron::immutable_queue<u64> q;
  u64 sum = 0;
  for ( usize block = 0; block < persistent_rounds; ++block ) {
    for ( usize i = 0; i < capacity; ++i ) q = q.push(block * capacity + i);
    for ( usize i = 0; i < capacity; ++i ) {
      sum += q.front();
      q = q.pop();
    }
    if ( !q.empty() ) __builtin_trap();
  }
  return sum;
}

struct workload {
  const char *name;
  u64 (*run)();
  bool count_only = false;
  usize count = rounds * capacity;
};

constexpr workload workloads[] = {
  { "queue", transfer<micron::queue<u64, capacity>> },
  { "conqueue", transfer<micron::conqueue<u64, capacity>> },
  { "conqueue_batch", batch },
  { "spsc", transfer<micron::spsc_queue<u64, capacity>> },
  { "spsc_poll", poll<micron::spsc_queue<u64, capacity>>, true },
  { "disruptor", transfer<micron::disruptor<u64, capacity>> },
  { "disruptor_poll", poll<micron::disruptor<u64, capacity>>, true },
  { "crossbeam", transfer<micron::crossbeam<u64, capacity>> },
  { "static_mpmc", transfer<micron::static_mpmc<u64, capacity>> },
  { "static_clear", transfer<micron::static_mpmc<u64, capacity>, true>, true },
  { "lambda", tasks<false> },
  { "lambda_irregular", tasks<false, 1000>, false, rounds * 1000 },
  { "lambda_clear", tasks<true>, true },
  { "chase", transfer<micron::chase_lev<u64, capacity>> },
  { "chase_grow", transfer<micron::chase_lev_grow<u64, capacity>> },
  { "immutable", persistent, false, persistent_rounds * capacity },
};

}      // namespace

int
main(int argc, char **argv)
{
  bool found = false;
  for ( const workload &w : workloads ) {
    if ( argc > 1 && micron::strcmp(argv[1], w.name) != 0 ) continue;
    const u64 count = w.count;
    const u64 sum = w.run();
    micron::io::println(w.name, " items=", count, " checksum=", sum);
    if ( sum != (w.count_only ? count : count * (count - 1) / 2) ) return 2;
    found = true;
  }
  return found ? 0 : 1;
}
