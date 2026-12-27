//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1
#include "../../src/sync/pause.hpp"
#include "../../src/thread/thread_types/group_thread.hpp"
#include "../snowball/snowball.hpp"

namespace mc = micron;
namespace mt = mc::micthread;

namespace
{
struct state {
  mc::atomic_token<int> tid{ 0 }, go{ 0 };
  char final_name[16]{};
};

constexpr char initial[] = "m-worker";
constexpr char renamed[] = "a\n1234567890123";
static_assert(sizeof(renamed) == 16);

int
worker(state *s)
{
  const auto self = mt::self();
  mt::set_name(self, initial);
  s->tid.store(self, mc::memory_order_release);
  while ( !s->go.get(mc::memory_order_acquire) ) mc::yield();
  return mt::get_name(self, s->final_name, sizeof(s->final_name));
}

void
names()
{
  state s;
  constexpr usize bytes = 512 * 1024;
  auto *stack = mc::addrmap(bytes);
  sb::require(stack && !mc::mmap_failed(stack));
  mc::group_thread<> t(mc::__thread_attr_with_stack(mc::posix::getpid(), mc::posix::sched_other, stack, bytes), worker, &s);
  const bool ready = mc::until_timeout(10000.0, [&] { return s.tid.get(mc::memory_order_acquire) > 0; });
  const int tid = s.tid.get(mc::memory_order_acquire);
  char name[16]{}, small[4]{ 0, 0, 0, '!' }, full[16]{};
  const int rc = mt::get_name(tid, name, sizeof(name));
  const int rc2 = mt::get_name(tid, small, 3);

  // A null-terminated name, followed immediately by an unreadable page.
  constexpr usize page = 65536;
  auto *mem = mc::mmap(nullptr, 2 * page, mc::prot_read | mc::prot_write, mc::map_anonymous | mc::map_private, -1, 0);
  sb::require(!mc::mmap_failed(mem));
  auto *end = reinterpret_cast<char *>(mem) + page;
  sb::require(mc::mprotect(end, page, mc::prot_none) == 0);
  __builtin_memcpy(end - sizeof(renamed), renamed, sizeof(renamed));
  mt::set_name(tid, end - sizeof(renamed));
  sb::require(mc::munmap(mem, 2 * page) == 0);
  const int rc3 = mt::get_name(tid, full, sizeof(full));
  s.go.store(1, mc::memory_order_release);
  sb::require(t.join() == 0);
  sb::require(ready && tid != mt::self() && rc == 0 && rc2 == 0 && rc3 == 0);
  sb::require(!__builtin_memcmp(name, initial, sizeof(initial)));
  sb::require(!__builtin_memcmp(small, "m-\0!", 4));
  sb::require(!__builtin_memcmp(full, renamed, sizeof(renamed)));
  sb::require(!__builtin_memcmp(s.final_name, renamed, sizeof(renamed)));
  sb::require(mt::get_name(-1, full, sizeof(full)) == -EINVAL && full[0] == 0);
  sb::require(mt::get_name(tid, nullptr, 3) == -EINVAL);
  sb::require(mt::get_name(tid, small, 0) == -EINVAL && small[0] == 'm');
}

struct tracked {
  int *live;
  bool fail;

  tracked(int &count, bool f = false) : live(&count), fail(f) { ++*live; }

  tracked(const tracked &other) : live(other.live), fail(other.fail)
  {
#if defined(__micron_exceptions)
    if ( fail ) throw 7;
#endif
    ++*live;
  }

  ~tracked() { --*live; }
};

int
callback(const tracked &, const tracked &)
{
  return 42;
}

int
empty()
{
  return 5;
}

void
payloads()
{
  int live = 0;
  long ctid = 77;
  {
    tracked arg(live);
    sb::require(mt::spawn<callback>(nullptr, 0, 0, &ctid, arg, arg) == mt::thread_failed);
    sb::require(live == 1 && !ctid);
    using box = mc::posix::__thr_payload<callback, tracked, tracked>;
    auto *p = box::make(arg, arg);
    sb::require(live == 3 && box::thunk(p) == 42 && live == 1);
    using zero = mc::posix::__thr_payload<empty>;
    sb::require(zero::thunk(zero::make()) == 5);
#if defined(__micron_exceptions)
    tracked bad(live, true);
    bool caught = false;
    try {
      mt::spawn<callback>(nullptr, 0, 0, &ctid, arg, bad);
    } catch ( int e ) {
      caught = e == 7;
    }
    sb::require(caught && live == 2);
#endif
  }
  sb::require(live == 0);
}
}      // namespace

int
main()
{
  sb::test_case("thread payloads release every constructed argument, including partial launches");
  payloads();
  sb::end_test_case();
  sb::test_case("FreeBSD worker names use the requested kernel tid and respect both bounds");
  names();
  sb::end_test_case();
  return 1;
}
