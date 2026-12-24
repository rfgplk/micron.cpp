//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1
#include "../../src/thread/thread_types/group_thread.hpp"
#include "../../src/sync/pause.hpp"
#include "../snowball/snowball.hpp"

#ifndef MICRON_STACK_ROUNDS
#define MICRON_STACK_ROUNDS 4
#endif

namespace mc = micron;
namespace
{
constexpr usize kib = 1024;
constexpr u32 seed = 0x54f13abdu;
alignas(256) thread_local u32 stamp = seed;
alignas(64) thread_local byte scratch[4096] = {};
mc::atomic_token<u32> completed{ 0 }, bad_destructors{ 0 };

struct lifetime {
  u32 expected = 0;
  ~lifetime()
  {
    if ( !expected || expected != stamp || scratch[4095] != static_cast<byte>(expected) )
      bad_destructors.fetch_add(1, mc::memory_order_relaxed);
    completed.fetch_add(1, mc::memory_order_release);
  }
};

thread_local lifetime sentinel;

struct wave {
  mc::atomic_token<u32> ready{ 0 }, go{ 0 };
};

struct record {
  uintptr_t lo, hi;
  uintptr_t tls, local;
  u32 id;
  bool clean;
};

mc::thread_attr_t
prepare(record &r, usize bytes, u32 id)
{
  auto *base = mc::addrmap(bytes);
  sb::require(base && !mc::mmap_failed(base));
  const auto addr = reinterpret_cast<uintptr_t>(base);
  r = { addr, addr + bytes, 0, 0, id, true };
  return mc::__thread_attr_with_stack(mc::posix::getpid(), mc::posix::sched_other, base, bytes);
}

[[gnu::noinline]] u32
worker(wave *w, record *r)
{
  const auto depth = (r->hi - r->lo) / 4;
  auto *space = static_cast<volatile byte *>(__builtin_alloca(depth));
  r->local = reinterpret_cast<uintptr_t>(space);
  r->tls = reinterpret_cast<uintptr_t>(&stamp);
  r->clean = stamp == seed && sentinel.expected == 0 && r->tls % 256 == 0;
  for ( auto &b : scratch ) r->clean &= (b == 0);
  for ( usize offset = 0; offset < depth; offset += 4096 ) space[offset] = static_cast<byte>(r->id + offset / 4096);
  stamp = sentinel.expected = r->id;
  scratch[0] = scratch[4095] = static_cast<byte>(r->id);
  w->ready.fetch_add(1, mc::memory_order_acq_rel);
  while ( !w->go.get(mc::memory_order_acquire) ) mc::yield();
  for ( usize offset = 0; offset < depth; offset += 4096 )
    r->clean &= (space[offset] == static_cast<byte>(r->id + offset / 4096));
  r->clean &= scratch[0] == static_cast<byte>(r->id);
  return stamp;
}

void
run_wave(usize bytes, u32 first)
{
  wave w;
  record rows[4]{};
  const u32 before = completed.get(mc::memory_order_acquire);
  mc::group_thread<> a(prepare(rows[0], bytes, first), worker, &w, rows + 0);
  mc::group_thread<> b(prepare(rows[1], bytes, first + 1), worker, &w, rows + 1);
  mc::group_thread<> c(prepare(rows[2], bytes, first + 2), worker, &w, rows + 2);
  mc::group_thread<> d(prepare(rows[3], bytes, first + 3), worker, &w, rows + 3);
  const bool ready = mc::until_timeout(10000.0, [&] { return w.ready.get(mc::memory_order_acquire) == 4; });
  w.go.store(1, mc::memory_order_release);
  sb::require(ready);
  mc::group_thread<> *threads[] = { &a, &b, &c, &d };
  for ( usize i = 0; i < 4; ++i ) {
    sb::require(threads[i]->result<u32>() == rows[i].id);
    sb::require(threads[i]->join() == 0 && threads[i]->try_join() == 0);
    sb::require(rows[i].clean && rows[i].local >= rows[i].lo + mc::micthread::__guard_size());
    sb::require(rows[i].local + bytes / 4 <= rows[i].hi);
    sb::require(rows[i].tls != reinterpret_cast<uintptr_t>(&stamp));
    for ( usize j = 0; j < i; ++j ) sb::require(rows[i].tls != rows[j].tls);
  }
  sb::require(completed.get(mc::memory_order_acquire) == before + 4);
  sb::require(bad_destructors.get(mc::memory_order_acquire) == 0);
  sb::require(stamp == seed && !scratch[0] && !scratch[4095]);
}
}      // namespace

int
main()
{
  sb::test_case("aligned initialized TLS, zero fill, stack pressure and destructors across concurrent waves");
  constexpr usize sizes[] = { 64 * kib, 128 * kib, 192 * kib, 256 * kib, 512 * kib, 1024 * kib, 4096 * kib };
  u32 first = 1;
  for ( unsigned round = 0; round < MICRON_STACK_ROUNDS; ++round ) {
    for ( usize i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i ) {
      const auto bytes = sizes[(i + round) % (sizeof(sizes) / sizeof(sizes[0]))];
      // On a 64 KiB page kernel a 64 KiB mapping cannot contain a guard and a worker.
      if ( bytes <= mc::micthread::__guard_size() ) continue;
#if defined(__micron_arch_arm64) && !defined(__micron_freestanding)
      // GNU pthreads check the usable extent after the caller-provided guard.
      if ( bytes - mc::micthread::__guard_size() < 131072 ) {
        record r{};
        auto attr = prepare(r, bytes, 0);
        bool rejected = false;
        try {
          mc::group_thread<> too_small(attr, [] { });
        } catch ( const mc::except::thread_error & ) {
          rejected = true;
        }
        unsigned char resident;
        sb::require(rejected && mc::mincore(attr.stack_addr, 1, &resident) == -ENOMEM);
        continue;
      }
#endif
      run_wave(bytes, first);
      first += 4;
    }
  }
  sb::require(completed.get(mc::memory_order_acquire) == first - 1);
  sb::end_test_case();
  return 1;
}
