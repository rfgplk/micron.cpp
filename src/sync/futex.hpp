//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../types.hpp"

#include "../bits/__pause.hpp"
#include "../errno.hpp"
#include "../bits/__posix_time_types.hpp"
#include "../port/wait.hpp"
#include "../type_traits.hpp"

#include "../atomic/atomic.hpp"
#include "../atomic/intrin.hpp"
#include "../except.hpp"

namespace micron
{

// Keep the low-level futex interface on Linux and WebAssembly. Kernel and
// metal consumers use the typed wait and wake helpers below via the port.
#if defined(__micron_port_linux) || defined(__micron_port_wasm)
using port::futex_clock_realtime;
using port::futex_cmp_requeue;
using port::futex_cmp_requeue_pi;
using port::futex_fd;
using port::futex_futex_lock_pi2;
using port::futex_lock_pi;
using port::futex_private_flag;
using port::futex_requeue;
using port::futex_trylock_pi;
using port::futex_unlock_pi;
using port::futex_wait;
using port::futex_wait_bitset;
using port::futex_wait_requeue_pi;
using port::futex_wake;
using port::futex_wake_bitset;
using port::futex_wake_op;

[[gnu::always_inline]] inline auto
__futex(u32 *addr, int futex, u32 val, timespec_t *timeout, u32 *addr2, u32 val2)
{
#if defined(__micron_port_wasm)
  return wasm::futex(addr, futex, val, timeout, addr2, val2);
#else
  return port::__futex_linux(addr, futex, val, timeout, addr2, val2);
#endif
}
#endif

// A single recoverable wait. Callers recheck their predicate after every
// return, including interruptions, value changes and spurious wakeups.
[[nodiscard]] inline int
try_wait_futex(u32 *ptr, u32 expected, timespec_t *timeout = nullptr) noexcept
{
  if ( !ptr ) return -error::invalid_arg;
  if ( atom::load(ptr, static_cast<int>(memory_order_acquire)) != expected ) return 0;
  if ( !timeout ) return static_cast<int>(port::wait(ptr, expected, -1));
  if ( timeout->tv_sec < 0 || timeout->tv_nsec < 0 || timeout->tv_nsec >= 1'000'000'000 ) return -error::invalid_arg;
  i64 ns;
  if ( __builtin_mul_overflow(timeout->tv_sec, 1'000'000'000LL, &ns) || __builtin_add_overflow(ns, timeout->tv_nsec, &ns) )
    ns = 0x7fffffffffffffffLL;
  return static_cast<int>(port::wait(ptr, expected, ns));
}

template<typename T>
  requires(sizeof(T) == 4)
void
wait_futex(T *ptr, decay_t<T> expected)
{
  while ( atom::load(ptr, (int)memory_order_acquire) == expected ) {
    // -1 is "wait forever". -11 is EAGAIN (the word already changed, which is not an error) and
    // -4 is EINTR; every other negative return is a broken wait and must not be spun on.
    auto ret = port::wait(reinterpret_cast<u32 *>(const_cast<decay_t<T> *>(ptr)), static_cast<u32>(expected), -1);
    if ( ret < 0 and ret != -11 and ret != -4 ) {
      micron::exc<except::thread_error>("futex wait failed");
    }
  }
}

template<typename T>
  requires(sizeof(T) == 4)
void
release_futex(T *ptr, decay_t<T> to_store, u32 cnt = 1)
{
  atom::store(ptr, to_store, (int)memory_order_release);
  port::wake(reinterpret_cast<u32 *>(ptr), static_cast<i32>(cnt));
}

template<typename T>
  requires(sizeof(T) == 4)
void
wake_futex(T *ptr, int cnt = 1)
{
  port::wake(reinterpret_cast<u32 *>(const_cast<decay_t<T> *>(ptr)), static_cast<i32>(cnt));
}

// __D is the unlocked value
// __L is the locked value
template<typename T = u32, T __D = 0, T __L = 1>
  requires(micron::is_integral_v<T> && __D != __L)
struct futex {
  T __value;
  ~futex() = default;
  futex(void) : __value(__D) { };
  futex(const futex &) = delete;
  futex(futex &&) = delete;
  futex &operator=(const futex &) = delete;
  futex &operator=(futex &&) = delete;

  void
  wait()
  {
    for ( ;; ) {
      T expected = __D;
      // A spurious weak-CAS failure on __D would park on an unlocked word.
      if ( atom::cmp_exchange_strong(&__value, &expected, __L) ) return;
      if constexpr ( sizeof(T) == sizeof(u32) ) {
        auto ret = port::wait(reinterpret_cast<u32 *>(&__value), static_cast<u32>(expected), -1);
        if ( ret < 0 && ret != -error::try_again && ret != -error::interrupted ) micron::exc<except::thread_error>("futex wait failed");
      } else {
        // Linux compares exactly four bytes. Never include a neighbour or truncate a sentinel.
        while ( atom::load(&__value, atomic_relaxed) != __D ) __cpu_pause();
      }
    }
  }

  void
  release()
  {
    atom::store(&__value, __D, atomic_seq_cst);
    if constexpr ( sizeof(T) == sizeof(u32) ) micron::wake_futex(&__value);
  }
};

};      // namespace micron
