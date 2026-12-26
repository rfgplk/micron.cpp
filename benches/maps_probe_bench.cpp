//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include <micron/io/console.hpp>
#include <micron/maps/hopscotch.hpp>

namespace
{
using table = micron::hopscotch_map<u64, u64>;
constexpr usize requests = 8192;
constexpr usize rounds = 512;
constexpr usize operations = requests * rounds;

u64
mix(u64 x)
{
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
  return x ^ (x >> 31);
}

[[gnu::noinline]] u64
lookup(const table &map, const u64 *queries)
{
  u64 sum = 0;
  for ( usize r = 0; r < rounds; ++r ) {
    asm volatile("" ::: "memory");
    for ( usize i = 0; i < requests; ++i ) {
      const auto *v = map.find_hash(queries[i]);
      sum += v ? *v : 0;
    }
  }
  return sum;
}

[[gnu::noinline]] u64
churn(table &map, const u64 *queries)
{
  u64 sum = 0;
  for ( usize r = 0; r < rounds; ++r ) {
    asm volatile("" ::: "memory");
    for ( usize i = 0; i < requests; ++i ) {
      if ( !map.erase_hash(queries[i]) ) __builtin_trap();
      sum += *map.insert_asis(queries[i], queries[i]);
    }
  }
  return sum;
}

enum mode { hit, miss, mixed, replace };

struct workload {
  const char *name;
  usize slots;
  mode op;
};

constexpr workload workloads[] = {
  { "hit", 2048, hit }, { "miss", 2048, miss }, { "mixed", 2048, mixed }, { "churn", 2048, replace }, { "small", 256, mixed },
};

bool
run(const workload &w)
{
  table map(w.slots * sizeof(table::value_type));
  const usize n = w.slots * 3 / 4;
  for ( usize i = 1; i <= n; ++i ) map.insert_asis(mix(i), mix(i));
  if ( map.size() != n || map.__slot_count() != w.slots ) return false;

  u64 queries[requests];
  u64 expected = 0;
  for ( usize i = 0; i < requests; ++i ) {
    const u64 x = mix(0x53f174e2ull + i);
    const bool absent = w.op == miss || (w.op == mixed && (x >> 63));
    queries[i] = mix(absent ? n + i + 1 : x % n + 1);
    if ( !absent ) expected += queries[i];
  }

  const u64 sum = w.op == replace ? churn(map, queries) : lookup(map, queries);
  micron::io::println(w.name, " slots=", map.__slot_count(), " operations=", operations, " checksum=", sum);
  return map.size() == n && map.__slot_count() == w.slots && sum == expected * rounds;
}
}      // namespace

int
main(int argc, char **argv)
{
  bool found = false;
  for ( const workload &w : workloads ) {
    if ( argc > 1 && micron::strcmp(argv[1], w.name) != 0 ) continue;
    if ( !run(w) ) return 2;
    found = true;
  }
  return found ? 0 : 1;
}
