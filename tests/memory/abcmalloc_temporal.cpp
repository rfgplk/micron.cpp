//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#define MICRON_ABC_MT 1
#define MICRON_ABC_STATS
#define MICRON_ABC_MAX_ARENAS 1
#define MICRON_ABC_INSPECT_DETAILS
#include "../../src/bits/__arch.hpp"
// Keep hosted thread-runtime grants off the sheets being relinquished.
#if !defined(__micron_freestanding)
#define ABCMALLOC_DISABLE
#endif
#include "../../src/cmalloc.hpp"
#include "../../src/thread/thread.hpp"
#include "../../src/thread/thread_types/auto_thread.hpp"

namespace
{
#if defined(MICRON_MALLOC_IMPL_FIB)
constexpr auto details = abc::__fib_detail_builder::make();
static_assert(details.remote_tail_bytes == sizeof(u64));
static_assert(details.region_frozen == __builtin_offsetof(abc::__fib_region, frozen));
static_assert(details.region_frozen + sizeof(bool) <= abc::__ins::__self.region_size);
#else
static_assert(abc::__ins::details.values[abc::inspection::remote_tail_bytes] == sizeof(u64));
static_assert(abc::__ins::details.values[abc::inspection::tlsf_requested] == abc::__ins::details.values[abc::inspection::tlsf_next]);
static_assert(abc::__ins::details.values[abc::inspection::node_frozen] + sizeof(usize *) <= abc::__ins::__self.sizeof_node);
#endif

int
handoff()
{
  constexpr usize sizes[]{ 96, 1500, 8192 };
  byte *held[3]{};
  abc::__arena *owner{};
  int result = 0;
  micron::auto_thread<> first([&] {
    owner = abc::__current_arena();
    for ( unsigned i = 0; i < 3; ++i ) {
      auto *p = held[i] = abc::launder(sizes[i]);
      if ( !p || abc::launder(sizes[i]) != p ) {
        result = 17;
        return;
      }
      p[sizes[i] - 1] = 77;
    }
  });
  first.join();
  if ( result ) return result;
  // A subsequent thread can reclaim a stale TID and hide a missed exit hook.
  if ( owner == abc::__arena_pool[0] ) {
    if ( abc::__arena_owner[0].get() != abc::__arena_slot_free ) return 22;
  } else {
    auto *node = abc::__overflow_head.get();
    while ( node && &node->arena != owner ) node = node->next;
    if ( !node || node->owner.get() != abc::__arena_slot_free ) return 23;
  }
  micron::auto_thread<> successor([&] {
    if ( abc::__current_arena() != owner ) {
      result = 2;
      return;
    }
    for ( unsigned i = 0; i < 3; ++i ) {
      auto *p = abc::launder(sizes[i]);
      if ( !p || p == held[i] || !abc::is_present(held[i]) || held[i][sizes[i] - 1] != 77 ) {
        result = 3;
        return;
      }
      abc::dealloc(held[i]);
      abc::dealloc(p);
    }
  });
  successor.join();
  return result;
}

void
drain_releases()
{
#if defined(MICRON_MALLOC_IMPL_FIB)
  // A lookup polls only part of the inbox. The producers have stopped at these checkpoints.
  auto *owner = abc::__current_arena();
  while ( owner->__remote_drain() ) {
  }
#else
  (void)abc::__current_arena();
#endif
}

int
exercise()
{
  // Fill the inbox and spill while the owner is idle. No release may
  // modify a frozen grant, including a block already in the free cache.
  byte *items[130]{};
  for ( auto &p : items ) {
    p = abc::alloc(96);
    if ( !p ) return 8;
    p[0] = 77;
  }
  abc::dealloc(items[129], 96);
  abc::freeze(items[0]);
  micron::auto_thread<> producer([&] {
    for ( unsigned i = 1; i < 129; ++i ) {
      if ( i & 1 )
        abc::dealloc(items[i], 96);
      else
        abc::retire(items[i]);
    }
  });
  producer.join();
  drain_releases();
  for ( unsigned i = 1; i < 130; ++i )
    if ( abc::is_present(items[i]) ) return 9;
  if ( !abc::is_present(items[0]) || items[0][0] != 77 ) return 10;
  auto *copy = static_cast<byte *>(abc::realloc(items[0], 95));
  if ( !copy || copy == items[0] || copy[0] != 77 || abc::within(items[0]) ) return 11;
  abc::dealloc(copy);

  // The last release of this sheet also has to work from overflow.
  auto *last = abc::alloc(96);
  abc::freeze(last);
  for ( unsigned i = 0; i < 64; ++i ) items[i] = abc::alloc(1024);
  micron::auto_thread<> spill([&] {
    for ( unsigned i = 0; i < 64; ++i ) abc::dealloc(items[i]);
    abc::dealloc(last);
  });
  spill.join();
  drain_releases();
  if ( abc::within(last) ) return 16;

  if constexpr ( abc::__default_redzone ) {
    const auto usage = abc::get_stats().current_memory_usage;
    auto resized = abc::balloc(125);
    auto shrunk = abc::resize_chunk(resized, 100, 100);
    if ( shrunk.ptr != resized.ptr || abc::get_stats().current_memory_usage != usage + 100 ) return 18;
    abc::dealloc(shrunk.ptr);
    if ( abc::get_stats().current_memory_usage != usage ) return 19;
    auto chunk = abc::launder_chunk(125);
    if ( !chunk.ptr || chunk.len != 125 || abc::query_size(chunk.ptr) != chunk.len ) return 12;
    chunk = abc::resize_chunk(chunk, 100, 100);
    if ( !chunk.ptr || chunk.len != 100 || abc::query_size(chunk.ptr) != 100 ) return 13;
    chunk.ptr[99] = 18;
    micron::auto_thread<> mover([&] { copy = static_cast<byte *>(abc::realloc(chunk.ptr, 256)); });
    mover.join();
    drain_releases();
    if ( !copy || copy[99] != 18 || abc::is_present(chunk.ptr) ) return 14;
    abc::dealloc(copy);
    for ( auto &p : items ) p = abc::alloc(1);
    micron::auto_thread<> tiny([&] {
      for ( auto *p : items ) abc::dealloc(p, 1);
    });
    tiny.join();
    drain_releases();
    for ( auto *p : items )
      if ( abc::is_present(p) ) return 15;
  }

  constexpr usize sizes[]{ 96, 1500, 8192 };
  for ( usize size : sizes ) {
    auto *p = abc::launder(size);
    abc::retire(p);
    auto *q = abc::launder(size);
    if ( q == p || !abc::is_present(q) ) return 4;
    abc::dealloc(q, size);
    auto *regular = abc::alloc(size);
    auto *fresh = abc::launder(size);
    if ( !regular || !fresh || regular == fresh || !abc::is_present(fresh) ) return 5;
    abc::dealloc(regular);
    abc::freeze(fresh);
    auto *next = abc::launder(size);
    if ( !next || next == fresh ) return 6;
    next[0] = 42;
    abc::relinquish(fresh);
    if ( abc::within(fresh) || !abc::is_present(next) ) return 7;
    abc::dealloc(next);
  }
  return 1;
}

int
concurrent_freeze()
{
  constexpr unsigned rounds = 64;
#if defined(MICRON_MALLOC_IMPL_FIB)
  // Ordinary windows mix sizes. Keep the mapping being revoked separate from the owner's writable slots.
  constexpr usize sheet_bytes = abc::__fib_direct_limit + 1;
#else
  constexpr usize sheet_bytes = 8192;
#endif
  micron::atomic_token<unsigned> phase{ 0 };
  byte *sheet = nullptr;
  byte *release[80]{};
  micron::auto_thread<> worker([&] {
    for ( unsigned i = 0; i < rounds; ++i ) {
      while ( phase.get(micron::memory_order_acquire) != 2 * i + 1 ) __cpu_pause();
      for ( auto *p : release ) abc::dealloc(p);
      if ( i & 1 )
        abc::freeze(sheet);
      else
        abc::relinquish(sheet);
      phase.store(2 * i + 2, micron::memory_order_release);
    }
  });
  int result = 1;
  for ( unsigned i = 0; i < rounds; ++i ) {
    sheet = abc::alloc(sheet_bytes);
    for ( auto &p : release ) p = abc::alloc(96);
    phase.store(2 * i + 1, micron::memory_order_release);
    do {
      auto *p = abc::alloc(96);
      if ( !p ) {
        result = 22;
        continue;
      }
      p[95] = 42;
      abc::dealloc(p, 96);
    } while ( phase.get(micron::memory_order_acquire) != 2 * i + 2 );
    drain_releases();
    if ( i & 1 ) abc::dealloc(sheet);
    if ( abc::within(sheet) ) result = 20;
    for ( auto *p : release )
      if ( abc::is_present(p) ) result = 21;
  }
  worker.join();
  return result;
}
}      // namespace

int
main()
{
  if ( int result = handoff() ) return result;
  (void)abc::__current_arena();
  if ( int result = handoff() ) return result;
  if ( int result = exercise(); result != 1 ) return result;
  return concurrent_freeze();
}
