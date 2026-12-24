//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../src/io/console.hpp"
#include "../src/linux/sys/time.hpp"
#include "../src/sort/sorts.hpp"
#include "../src/vector/vector.hpp"

namespace
{
constexpr usize n = 4096;
constexpr usize samples = 7;

u64
now()
{
  micron::timespec_t t{};
  micron::clock_gettime(micron::clock_thread_cputime_id, t);
  return u64(t.tv_sec) * 1000000000 + t.tv_nsec;
}

template<typename Sort>
void
measure(const char *label, u32 mask, usize repeats, Sort sort)
{
  micron::vector<u32> input(n), work(n);
  u32 state = 0x37804c19;
  for ( auto &v : input ) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    v = state & mask;
  }

  u64 times[samples]{};
  for ( usize run = 0; run <= samples; ++run ) {
    const auto start = now();
    for ( usize j = 0; j < repeats; ++j ) {
      for ( usize i = 0; i < n; ++i ) work[i] = input[i];
      asm volatile("" ::: "memory");
      sort(work);
      asm volatile("" ::: "memory");
    }
    const auto elapsed = now() - start;
    if ( !micron::sort::is_sorted(work) ) __builtin_trap();
    if ( run ) times[run - 1] = elapsed;
  }
  for ( usize i = 1; i < samples; ++i )
    for ( usize j = i; j && times[j] < times[j - 1]; --j ) micron::swap(times[j], times[j - 1]);
  micron::io::println(label, "  ", times[samples / 2] / repeats, " ns/sort");
}
}      // namespace

int
main()
{
  auto quick = [](auto &v) { micron::sort::quick(v); };
  measure("quick equal", 0, 3, quick);
  measure("quick 16 keys", 15, 16, quick);
  measure("quick full range", ~u32{ 0 }, 64, quick);
  measure("counting 16 keys", 15, 256, [](auto &v) { micron::sort::counting(v); });
  measure("radix full range", ~u32{ 0 }, 160, [](auto &v) { micron::sort::radix(v); });
  return 0;
}
