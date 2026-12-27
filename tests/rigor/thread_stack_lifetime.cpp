//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1
#include "../../src/sync/pause.hpp"
#include "../../src/thread/arena.hpp"
#include "../snowball/snowball.hpp"

namespace mc = micron;

namespace
{
constexpr usize kib = 1024;
constexpr usize capacity = 512 * kib;

bool
mapped(addr_t *base)
{
  unsigned char page;
  return mc::mincore(base, 1, &page) == 0;
}

#if defined(__micron_exceptions)
struct refused { };

struct refusing_capture {
  refusing_capture() = default;

  refusing_capture(const refusing_capture &) { throw refused{}; }

  void
  operator()() const
  {
  }
};

template<typename Thread>
void
capture_failure(bool owned)
{
  auto *base = mc::addrmap(capacity);
  sb::require(!mc::mmap_failed(base));
  auto attr = mc::__thread_attr_with_stack(mc::posix::getpid(), mc::posix::sched_other, base, capacity);
  bool rejected = false;
  try {
    refusing_capture fn;
    Thread thread(attr, fn);
  } catch ( const refused & ) {
    rejected = true;
  }
  sb::require(rejected && mapped(base) != owned);
  if ( !owned ) {
    *reinterpret_cast<volatile byte *>(base) = 19;
    sb::require(mc::munmap(base, capacity) == 0);
  }
}
#endif

void
arena()
{
  mc::atomic_token<u32> arrived{ 0 };
  addr_t *first, *second;
  {
    mc::arena::__concurrent_arena<> workers;
    auto job = [&arrived] { arrived.fetch_add(1, mc::memory_order_release); };
    auto &a = workers.create(job);
    auto &b = workers.create();
    b.thread[job];
    first = a.thread.stack();
    second = b.thread.stack();
    sb::require(first && second && first != second);
    sb::require(mc::until_timeout(5000.0, [&] { return arrived.get(mc::memory_order_acquire) == 2; }));
    workers.stop_all();
    sb::require(workers.join_all() == 0);
    sb::require(mapped(first) && mapped(second));
    *reinterpret_cast<volatile byte *>(first) = 31;
    *reinterpret_cast<volatile byte *>(second) = 47;
  }
  sb::require(!mapped(first) && !mapped(second));
}
}      // namespace

int
main()
{
  sb::test_case("guard validation leaves invalid mappings untouched");
  auto *base = mc::addrmap(capacity);
  sb::require(!mc::mmap_failed(base));
  const usize guard = mc::micthread::__guard_size();
  sb::require(!mc::micthread::guard_stack(static_cast<addr_t *>(nullptr), capacity).low);
  sb::require(!mc::micthread::guard_stack(base, 0).low);
  sb::require(!mc::micthread::guard_stack(base, guard).low);
  sb::require(!mc::micthread::guard_stack(base, guard + 1).low);
  sb::require(!mc::micthread::guard_stack(base, ~usize(0)).low);
#if defined(__micron_exceptions)
  for ( usize bytes : { usize{ 0 }, guard, guard + 1, ~usize(0) } ) {
    auto attr = mc::__thread_attr_with_stack(mc::posix::getpid(), mc::posix::sched_other, base, bytes);
    bool rejected = false;
    try {
      mc::group_thread<> worker(attr, [] { });
    } catch ( const mc::except::thread_error & ) {
      rejected = true;
    }
    sb::require(rejected && mapped(base));
  }
#endif
  *reinterpret_cast<volatile byte *>(base) = 65;
  sb::require(mc::munmap(base, capacity) == 0);
  sb::end_test_case();

#if defined(__micron_exceptions)
  sb::test_case("a failed launch reclaims an adopted stack and preserves borrowed stacks");
  capture_failure<mc::group_thread<>>(true);
  capture_failure<mc::void_thread<>>(false);
  capture_failure<mc::async_thread<>>(false);
  sb::end_test_case();
#endif

  sb::test_case("an arena retains joined worker stacks until its own teardown");
  for ( int i = 0; i < 4; ++i ) arena();
  sb::end_test_case();
  return 1;
}
