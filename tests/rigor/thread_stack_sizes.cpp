//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1
#include "../../src/sync/pause.hpp"
#include "../../src/thread/thread.hpp"
#include "../snowball/snowball.hpp"

namespace mc = micron;

namespace
{
constexpr usize kib = 1024;
#if defined(__micron_arch_arm64) && !defined(__micron_freestanding)
constexpr usize small = 192 * kib;      // GNU pthreads require 128 KiB above the guard
#else
constexpr usize small = 128 * kib;
#endif

mc::thread_attr_t
attrs(addr_t *base, usize size)
{
  return mc::__thread_attr_with_stack(mc::posix::getpid(), mc::posix::sched_other, base, size);
}

addr_t *
mapping(usize bytes)
{
  auto *p = mc::addrmap(bytes);
  sb::require(p && !mc::mmap_failed(p));
  return p;
}

bool
mapped(addr_t *p)
{
  unsigned char v = 0;
  return mc::mincore(p, 1, &v) == 0;
}

[[gnu::noinline]] usize
stack_address()
{
  volatile byte marker = 0;
  return reinterpret_cast<usize>(&marker);
}

template<usize Default>
void
adopt(usize bytes)
{
  // Reserve enough for both extents so the old launcher can be diagnosed without hitting an unrelated mapping.
  const usize reserved = (Default > bytes ? Default : bytes) + 128 * kib;
  auto *base = mapping(reserved);
  const usize low = reinterpret_cast<usize>(base);
  auto *neighbour = reinterpret_cast<addr_t *>(low + bytes);
  auto *last = reinterpret_cast<addr_t *>(low + bytes - 64 * kib);
  *reinterpret_cast<volatile byte *>(neighbour) = 0x5a;
  mc::group_thread<Default> thread(attrs(base, bytes), stack_address);
  const usize actual = thread.stack_size(), sp = thread.template result<usize>();
  sb::require(mc::until_timeout(5000.0, [&] { return thread.can_join() == 1; }));
  sb::require(thread.can_join() == 1);
#if defined(__micron_freestanding)
  sb::require(thread.try_join() == 0 && thread.join() == 0);
#else
  // The hosted thread ID can disappear before pthread_tryjoin_np completes.
  int status;
  sb::require(mc::until_timeout(5000.0, [&] {
    status = thread.try_join();
    return status != mc::error::busy;
  }));
  sb::require(status == 0 && thread.join() == 0);
#endif
  sb::require(sp > low && sp < low + bytes);
  sb::require(actual == bytes);
  sb::require(!mapped(base) && !mapped(last));
  sb::require(mapped(neighbour) && *reinterpret_cast<volatile byte *>(neighbour) == 0x5a);
  sb::require(mc::munmap(neighbour, reserved - bytes) == 0);
}

template<typename Thread>
void
borrow(usize bytes)
{
  constexpr usize reserved = 1024 * kib;
  auto *base = mapping(reserved);
  const usize low = reinterpret_cast<usize>(base);
  for ( int pass = 0; pass < 3; ++pass ) {
    mc::atomic_token<usize> address{ 0 };
    Thread thread(attrs(base, bytes));
    sb::require(thread.stack_size() == bytes);
    auto work = [&address]() { address.store(stack_address(), mc::memory_order_release); };
    thread[work];
    sb::require(mc::until_timeout(5000.0, [&]() { return address.get(mc::memory_order_acquire) != 0; }));
    const usize sp = address.get(mc::memory_order_acquire);
    sb::require(sp > low && sp < low + bytes);
    sb::require(thread.join() == 0 && thread.join() == 0);
    sb::require(mapped(base));
    // The guard belongs to the active worker. The caller regains the complete writable mapping.
    *reinterpret_cast<volatile byte *>(base) = static_cast<byte>(pass);
  }
  sb::require(mc::munmap(base, reserved) == 0);
}

template<usize Bytes, typename Thread>
void
owned()
{
  Thread worker(stack_address);
  auto *base = reinterpret_cast<addr_t *>(worker.stack());
  const auto low = reinterpret_cast<usize>(base);
  const usize sp = worker.template result<usize>();
  sb::require(worker.stack_size() == Bytes && sp > low && sp < low + Bytes);
  sb::require(worker.join() == 0 && !mapped(base));
}
}      // namespace

int
main()
{
  sb::test_case("adopted stack bounds and adjacent mapping lifetime");
  adopt<512 * kib>(small);
  adopt<128 * kib>(512 * kib);
  adopt<256 * kib>(256 * kib);
  adopt<512 * kib>(512 * kib);
  adopt<512 * kib>(1024 * kib);
  adopt<4096 * kib>(4096 * kib);
  sb::end_test_case();

  sb::test_case("borrowed worker stacks can be written and reused after join");
  for ( usize bytes : { small, 256u * kib, 512u * kib, 1024u * kib } ) {
    borrow<mc::void_thread<>>(bytes);
    borrow<mc::async_thread<>>(bytes);
  }
  sb::end_test_case();

  sb::test_case("internally allocated stacks are released on join");
  owned<small, mc::thread<small>>();
  owned<256 * kib, mc::auto_thread<256 * kib>>();
  owned<512 * kib, mc::thread<512 * kib>>();
  owned<1024 * kib, mc::auto_thread<1024 * kib>>();
  sb::end_test_case();
  return 1;
}
