//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

// Run all maps or pass one family name. Leave affinity and PMU counters to
// taskset + perf stat / bbench. Timings use CPU time on the calling thread.
#include <micron/io/console.hpp>
#include <micron/linux/sys/time.hpp>
#include <micron/maps.hpp>

namespace
{
constexpr usize population = 1536;
constexpr usize queries = 8192;
constexpr usize samples = 3;
constexpr u64 total = population * (population + 1) / 2;

u64 keys[population];
u64 mixed[queries], hot[queries];
micron::hash64_t hashes[queries];
u64 mixed_sum, hot_sum;

u64
mix(u64 x)
{
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
  return x ^ (x >> 31);
}

void
prepare()
{
  for ( usize i = 0; i < population; ++i ) keys[i] = mix(i + 1);
  for ( usize i = 0; i < queries; ++i ) {
    const u64 r = mix(i + 0x53f174e2ull);
    const usize index = r % population;
    const bool miss = (r >> 63) != 0;
    mixed[i] = miss ? mix(population + i + 1) : keys[index];
    hashes[i] = micron::hash<micron::hash64_t>(mixed[i]);
    mixed_sum += miss ? 0 : index + 1;
    const usize frequent = (r & 7) ? index % 64 : index;
    hot[i] = keys[frequent];
    hot_sum += frequent + 1;
  }
}

u64
now()
{
  micron::timespec_t ts{};
  micron::clock_gettime(micron::clock_thread_cputime_id, ts);
  return u64(ts.tv_sec) * 1000000000 + ts.tv_nsec;
}

template<class Fn>
void
measure(const char *family, const char *label, usize repeats, usize ops, u64 expected, Fn &&fn)
{
  u64 times[samples];
  for ( usize run = 0; run <= samples; ++run ) {
    const u64 start = now();
    u64 sum = 0;
    for ( usize i = 0; i < repeats; ++i ) {
      asm volatile("" ::: "memory");
      sum += fn();
    }
    const u64 elapsed = now() - start;
    if ( sum != repeats * expected ) {
      micron::io::println(family, " ", label, " checksum mismatch ", sum, " != ", repeats * expected);
      __builtin_trap();
    }
    if ( run ) times[run - 1] = elapsed;
  }
  for ( usize i = 1; i < samples; ++i )
    for ( usize j = i; j && times[j] < times[j - 1]; --j ) micron::swap(times[j], times[j - 1]);
  micron::io::println(family, " ", label, " ", times[samples / 2], " ns ", repeats * ops, " ops ", repeats * expected, " checksum");
}

template<class M> constexpr bool persistent = micron::is_same_v<typename M::mutability_type, micron::immutable_tag>;

template<class M>
M
build()
{
  M map = [] {
    if constexpr ( micron::is_same_v<M, micron::robin_map<u64, u64>> )
      return M(2048);
    else
      return M();
  }();
  for ( usize i = 0; i < population; ++i ) {
    if constexpr ( persistent<M> )
      map = map.insert(keys[i], u64(i + 1));
    else
      map.insert(keys[i], u64(i + 1));
  }
  return map;
}

template<class M>
u64
read(const M &map, const u64 *requests)
{
  u64 sum = 0;
  for ( usize i = 0; i < queries; ++i ) {
    if constexpr ( requires(u64 &out) { map.find(requests[i], out); } ) {
      u64 out;
      if ( map.find(requests[i], out) ) sum += out;
    } else {
      if ( const auto *v = map.find(requests[i]) ) sum += *v;
    }
  }
  return sum;
}

bool
same(const char *a, const char *b)
{
  while ( *a && *a == *b ) ++a, ++b;
  return *a == *b;
}

template<class M>
bool
run(const char *family, const char *filter)
{
  if ( filter && !same(family, filter) ) return false;
  measure(family, "build", 4, population, population, [] {
    auto map = build<M>();
    asm volatile("" : : "r"(&map) : "memory");
    return map.size();
  });

  auto map = build<M>();
  measure(family, "mixed", 32, queries, mixed_sum, [&] { return read(map, mixed); });
  measure(family, "hot", 32, queries, hot_sum, [&] { return read(map, hot); });

  if constexpr ( requires { map.find_hash(hashes[0], keys[0]); } || requires { map.find_hash(hashes[0]); }
                 || requires(u64 &out) { map.find_hash(hashes[0], keys[0], out); } ) {
    measure(family, "prehashed", 32, queries, mixed_sum, [&] {
      const M &view = map;
      u64 sum = 0;
      for ( usize i = 0; i < queries; ++i ) {
        if constexpr ( requires(u64 &out) { view.find_hash(hashes[i], mixed[i], out); } ) {
          u64 out;
          if ( view.find_hash(hashes[i], mixed[i], out) ) sum += out;
        } else if constexpr ( requires { view.find_hash(hashes[i]); } ) {
          if ( const auto *v = view.find_hash(hashes[i]) ) sum += *v;
        } else {
          if ( const auto *v = view.find_hash(hashes[i], mixed[i]) ) sum += *v;
        }
      }
      return sum;
    });
  }

  if constexpr ( persistent<M> ) {
    // Derive two versions per key, preserving the original and its live values.
    measure(family, "snapshot", 2, 2 * population, 3 * total, [&] {
      u64 sum = 0;
      for ( usize i = 0; i < population; ++i ) {
        auto updated = map.insert(keys[i], u64(2 * (i + 1)));
        auto missing = updated.erase(mix(population + i + 1));
        sum += map.at(keys[i]) + missing.at(keys[i]);
      }
      return sum;
    });
  } else {
    // Keep occupancy steady and leave tombstones wherever the map uses them.
    measure(family, "churn", 32, 2 * population, population, [&] {
      u64 removed = 0;
      for ( usize i = 0; i < population; ++i ) {
        removed += map.erase(keys[i]);
        map.insert(keys[i], u64(i + 1));
      }
      return removed;
    });
  }
  measure(family, "visit", 128, population, total, [&] {
    u64 sum = 0;
    map.for_each([&](const u64 &, const u64 &value) { sum += value; });
    return sum;
  });
  return true;
}
}      // namespace

int
main(int argc, char **argv)
{
  if ( argc > 2 ) return 2;
  prepare();
  const char *filter = argc == 2 ? argv[1] : nullptr;
  bool matched = false;
  matched |= run<micron::robin_map<u64, u64>>("robin", filter);
  matched |= run<micron::conmap<u64, u64>>("conmap", filter);
  matched |= run<micron::stack_swiss_map<u64, u64, 2048>>("stack_swiss", filter);
  matched |= run<micron::heap_swiss_map<u64, u64>>("heap_swiss", filter);
  matched |= run<micron::hopscotch_map<u64, u64>>("hopscotch", filter);
  matched |= run<micron::rb_map<u64, u64>>("rb_map", filter);
  matched |= run<micron::btree_map<u64, u64>>("btree", filter);
  matched |= run<micron::immutable_map<u64, u64>>("immutable", filter);
  matched |= run<micron::immutable_table<u64, u64>>("itable", filter);
  matched |= run<micron::pmap<u64, u64>>("pmap", filter);
  return matched ? 0 : 2;
}
