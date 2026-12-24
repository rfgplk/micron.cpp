//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
//
// duck build benches/algorithm_ranges_bench.cpp -i . -i ./src --perf --fp --no-ssp --no-lto
// taskset -c 5 bin/algorithm_ranges_bench

#include "../external/bbench/bench.hpp"
#include "../src/algorithm.hpp"
#include "../src/io/console.hpp"

namespace
{
constexpr int n = 4096;
constexpr int m = 513;
constexpr int repetitions = 16;
constexpr int samples = 7;

alignas(64) int a[n], b[n], same[n], out[2 * n], keys[n];
alignas(64) u8 hay[n], needle[m];

template<typename Fn>
bool
measure(const char *name, u64 expected, Fn fn)
{
  u64 checksum = 0;
  auto batch = [&] {
    checksum = 0;
    for ( int i = 0; i < repetitions; ++i ) {
      asm volatile("" ::: "memory");
      checksum += static_cast<u64>(fn());
      asm volatile("" ::: "memory");
    }
  };
  batch();
  batch();
  if ( checksum != expected * repetitions ) {
    micron::console("bad checksum for ", name, " got ", checksum, " expected ", expected * repetitions);
    return false;
  }
  u64 ns[samples];
  for ( int i = 0; i < samples; ++i ) {
    auto result = bbench::benchmark_batch<bbench::time_resolution::ns, bbench::event_group<bbench::hardware_cycles>>(batch);
    if ( checksum != expected * repetitions || !(result.time > 0) ) return false;
    ns[i] = static_cast<u64>(result.time);
  }
  micron::console(name, " ", checksum, " ", ns[0], " ", ns[1], " ", ns[2], " ", ns[3], " ", ns[4], " ", ns[5], " ", ns[6]);
  return true;
}

bool
ordered_ranges()
{
  u64 lower = 0, upper = 0, hits = 0;
  for ( int key : keys ) {
    lower += (key + 1) / 2;
    upper += key / 2 + 1;
    hits += (key % 2 == 0);
  }
  auto queries = [&](const char *name, u64 expected, auto fn) {
    return measure(name, expected, [&] {
      u64 total = 0;
      for ( int key : keys ) total += fn(key);
      return total;
    });
  };
  if ( !queries("partition_point", lower, [](int key) { return micron::partition_point(a, a + n, [key](int x) { return x < key; }) - a; })
       || !queries("lower_bound", lower, [](int key) { return micron::lower_bound(a, a + n, key) - a; })
       || !queries("upper_bound", upper, [](int key) { return micron::upper_bound(a, a + n, key) - a; })
       || !queries("binary_search", hits, [](int key) { return micron::binary_search(a, a + n, key); })
       || !queries("equal_range", hits, [](int key) {
            const auto r = micron::equal_range(a, a + n, key);
            return r.b - r.a;
          }) )
    return false;
  constexpr int common = (n - 1) / 3 + 1;
  auto small = [](int x) { return x < n; };
  u64 count = 0;
  for ( int key : keys ) count += small(key);
  if ( !measure("partition_copy", count, [&] { return micron::partition_copy(keys, keys + n, out, out + n, small).a - out; })
       || !measure("copy_then_partition", count, [&] {
            micron::copy_n(keys, out, n);
            return micron::partition(out, out + n, small) - out;
          }) )
    return false;
  return measure("is_partitioned", 1, [] { return micron::is_partitioned(a, a + n, [](int x) { return x < n; }); })
         && measure("includes", 1, [] { return micron::includes(a, a + n, same, same + n - 1); })
         && measure("lexicographical_compare", 1, [] { return micron::lexicographical_compare(a, a + n - 1, same, same + n); })
         && measure("set_union", 2 * n - common, [] { return micron::set_union(a, a + n, b, b + n, out) - out; })
         && measure("set_intersection", common, [] { return micron::set_intersection(a, a + n, b, b + n, out) - out; })
         && measure("set_difference", n - common, [] { return micron::set_difference(a, a + n, b, b + n, out) - out; })
         && measure("set_symmetric_difference", 2 * (n - common),
                    [] { return micron::set_symmetric_difference(a, a + n, b, b + n, out) - out; });
}

bool
numeric_ranges()
{
  auto accumulate = [](int x, int &sum) { sum += x; };
  if ( !measure("for_each", n * (n - 1),
                [&] {
                  int sum = 0;
                  micron::for_each(a, a + n, [&](int x) { accumulate(x, sum); });
                  return sum;
                })
       || !measure("for_each_n", n * (n - 1), [&] {
            int sum = 0;
            micron::for_each_n(a, n, [&](int x) { accumulate(x, sum); });
            return sum;
          }) )
    return false;
  return measure("iota", n - 1,
                 [] {
                   micron::iota(out, out + n, 0);
                   return out[n - 1];
                 })
         && measure("inclusive_scan", n * (n - 1), [] { return micron::inclusive_scan(a, a + n, out)[-1]; })
         && measure("exclusive_scan", (n - 1) * (n - 2), [] { return micron::exclusive_scan(a, a + n, out, 0)[-1]; })
         && measure("adjacent_difference", 2, [] { return micron::adjacent_difference(a, a + n, out)[-1]; })
         && measure("next_permutation", 40320,
                    [] {
                      int w[] = { 0, 1, 2, 3, 4, 5, 6, 7 };
                      int count = 1;
                      while ( micron::next_permutation(w, w + 8) ) {
                        asm volatile("" : "+m"(w));
                        ++count;
                      }
                      return count;
                    })
         && measure("prev_permutation", 40320, [] {
              int w[] = { 7, 6, 5, 4, 3, 2, 1, 0 };
              int count = 1;
              while ( micron::prev_permutation(w, w + 8) ) {
                asm volatile("" : "+m"(w));
                ++count;
              }
              return count;
            });
}

bool
search_ranges()
{
  u32 state = 0x10385ab7u;
  auto next = [&] {
    state = state * 1664525u + 1013904223u;
    return static_cast<u8>(state >> 24);
  };
  for ( auto &x : hay ) x = next();
  for ( auto &x : needle ) x = next();
  if ( !measure("search_random_miss", 1, [] { return micron::search(hay, hay + n, needle, needle + m) == nullptr; })
       || !measure("find_end_random_miss", 1, [] { return micron::find_end(hay, hay + n, needle, needle + m) == nullptr; }) )
    return false;

  for ( auto &x : hay ) x = 1;
  for ( auto &x : needle ) x = 1;
  needle[m - 2] = 2;
  if ( !measure("search_periodic_miss", 1, [] { return micron::search(hay, hay + n, needle, needle + m) == nullptr; })
       || !measure("find_end_periodic_miss", 1, [] { return micron::find_end(hay, hay + n, needle, needle + m) == nullptr; }) )
    return false;
  for ( int i = 255; i < n; i += 256 ) hay[i] = 0;
  return measure("search_n_predicate_miss", 1,
                 [] { return micron::search_n(hay, hay + n, 256, u8(1), [](const u8 *x, const u8 *y) { return *x == *y; }) == nullptr; });
}
}      // namespace

int
main()
{
  u32 state = 0x7f4389e1u;
  for ( int i = 0; i < n; ++i ) {
    same[i] = a[i] = 2 * i;
    b[i] = 3 * i;
    state = state * 1664525u + 1013904223u;
    keys[i] = (state >> 8) % (2 * n);
  }
  micron::console("n=", n, " m=", m, " repetitions=", repetitions, " samples=", samples, " warmups=2");
  micron::console("algorithm checksum ns_1 ns_2 ns_3 ns_4 ns_5 ns_6 ns_7");
  return ordered_ranges() && numeric_ranges() && search_ranges() ? 0 : 2;
}
