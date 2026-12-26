//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1
#if defined(MICRON_MALLOC_IMPL_LEGACY) && !defined(MICRON_ABC_STATS)
#define MICRON_ABC_STATS
#endif
#include "../../src/cmalloc.hpp"
#include "../../src/sync/latch.hpp"
#include "../../src/thread/thread.hpp"
#include "../../src/thread/thread_types/auto_thread.hpp"

#include "../snowball/snowball.hpp"

namespace
{
using sb::require;
constexpr unsigned workers = 32, slots = 128;
micron::barrier phase(workers);

struct grant {
  byte *original;
  byte *resized;
};

grant blocks[workers][slots]{};

byte
pattern(unsigned key, usize i)
{
  return static_cast<byte>((key >> (8 * (i % 4))) ^ (i * 37u));
}

void
fill(byte *p, usize n, unsigned key)
{
  for ( usize i = 0; i < n; ++i ) p[i] = pattern(key, i);
}

bool
intact(const byte *p, usize n, unsigned key)
{
  for ( usize i = 0; i < n; ++i )
    if ( p[i] != pattern(key, i) ) return false;
  return true;
}

void
worker(unsigned id)
{
  auto *arena = abc::__current_arena();
  require(arena != nullptr);
  constexpr usize sizes[] = { 17, 96, 257, 511, 1025, 4096, 4097, 16384 };
  constexpr unsigned count = sizeof(sizes) / sizeof(sizes[0]);
#if defined(MICRON_MALLOC_IMPL_LEGACY)
  // Exclude the allocations used to start the workers and initialize their arenas.
  phase.arrive_and_wait();
  const auto before = abc::stats();
  phase.arrive_and_wait();
#endif
  for ( unsigned round = 0; round < 8; ++round ) {
    for ( unsigned i = 0; i < slots; ++i ) {
      const usize n = sizes[(round + i) % count];
      auto *p = abc::alloc(n);
      require(p && abc::query_size(p) >= n && abc::__query_arena(p) == arena);
      fill(p, n, (round * workers + id) * slots + i);
      blocks[id][i].original = p;
    }
    phase.arrive_and_wait();

    // Each column is a permutation. Fifteen other workers resize grants from each owner.
    for ( unsigned i = 0; i < slots; ++i ) {
      const unsigned source = (id + 1 + i % 15) % workers;
      auto &b = blocks[source][i];
      const unsigned key = (round * workers + source) * slots + i;
      const usize n = sizes[(round + i) % count];
      const usize next = sizes[(round + i + count / 2) % count];
      require(intact(b.original, n, key));
      auto *p = static_cast<byte *>(abc::realloc(b.original, next));
      require(p && abc::query_size(p) >= next && abc::__query_arena(p) == arena);
      require(intact(p, n < next ? n : next, key));
      fill(p, next, ~key);
      b.resized = p;
    }
    phase.arrive_and_wait();

    // The opposite worker is neither the original owner nor any of its resizers.
    const unsigned source = (id + workers / 2) % workers;
    for ( unsigned i = 0; i < slots; ++i ) {
      const auto &b = blocks[source][i];
      const usize n = sizes[(round + i + count / 2) % count];
      require(intact(b.resized, n, ~((round * workers + source) * slots + i)));
      abc::dealloc(b.resized);
    }
    phase.arrive_and_wait();

    while ( arena->__remote_drain() ) {
    }
    phase.arrive_and_wait();
#if defined(MICRON_MALLOC_IMPL_LEGACY)
    // Coalescing can leave an old block address inside another TLSF block.
    if ( id == 0 ) {
      const auto after = abc::stats();
      const auto expected = 2u * workers * slots * (round + 1);
      require(after.enabled && after.alloc_requests - before.alloc_requests == expected);
      require(after.dealloc_requests - before.dealloc_requests == expected);
      require(after.total_memory_throughput - before.total_memory_throughput == after.total_memory_freed - before.total_memory_freed);
      require(after.current_memory_usage == before.current_memory_usage);
    }
#else
    for ( const auto &b : blocks[id] ) require(!abc::is_present(b.original) && !abc::is_present(b.resized));
#endif
    // No address may be recycled before every worker has checked the previous round.
    phase.arrive_and_wait();
  }
}
}      // namespace

int
main()
{
  sb::test_case("32 workers resize and release grants from distinct arenas");
  micron::__thread_pointer<micron::auto_thread<>> threads[workers];
  for ( unsigned i = 0; i < workers; ++i ) threads[i] = micron::solo::spawn<micron::auto_thread<>>(worker, i);
  for ( auto &thread : threads ) micron::solo::join(thread);
  sb::end_test_case();
  return 1;
}
