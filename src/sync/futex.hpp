//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../types.hpp"

#include "../bits/__pause.hpp"
#include "../errno.hpp"
#if defined(__micron_arch_wasm32)
#include "../bits/wasm/futex.hpp"
#include "../bits/wasm/time.hpp"
#else
#include "../kernel.hpp"
#include "../linux/sys/time.hpp"
#include "../syscall.hpp"
#endif
#include "../type_traits.hpp"

#include "../atomic/atomic.hpp"
#include "../atomic/intrin.hpp"
#include "../except.hpp"

namespace micron
{

constexpr static const u32 futex_wait = 0;
constexpr static const u32 futex_wake = 1;
constexpr static const u32 futex_fd = 2;
constexpr static const u32 futex_requeue = 3;
constexpr static const u32 futex_cmp_requeue = 4;
constexpr static const u32 futex_wake_op = 5;
constexpr static const u32 futex_lock_pi = 6;
constexpr static const u32 futex_unlock_pi = 7;
constexpr static const u32 futex_trylock_pi = 8;
constexpr static const u32 futex_wait_bitset = 9;
constexpr static const u32 futex_wake_bitset = 10;
constexpr static const u32 futex_wait_requeue_pi = 11;
constexpr static const u32 futex_cmp_requeue_pi = 12;
constexpr static const u32 futex_futex_lock_pi2 = 13;      // >=5.14
constexpr static const u32 futex_private_flag = 128;
constexpr static const u32 futex_clock_realtime = 256;

#if defined(__micron_arch_wasm32)
inline long
__futex(u32 *addr, int op, u32 val, timespec_t *timeout, u32 *addr2, u32 val2) noexcept
{
  return wasm::futex(addr, op, val, timeout, addr2, val2);
}
#else
#if defined(__micron_arch_width_32)
struct __futex_old_ts {
  i32 tv_sec;
  i32 tv_nsec;
};

inline kernel::probe_gate __futex_time64_gate{};
#endif

inline auto
__futex(u32 *addr, int futex, u32 val, timespec_t *timeout, u32 *addr2, u32 val2)
{
#if defined(__micron_arch_width_32)
  if ( timeout != nullptr ) {
    if ( __futex_time64_gate.open(kernel::feature::futex_time64) ) [[likely]] {
      const long r = micron::syscall(SYS_futex_time64, addr, futex, val, timeout, addr2, val2);
      // demote on ENOSYS only
      if ( r != -static_cast<long>(error::bad_syscall) ) return r;
      __futex_time64_gate.demote();
    }
    if ( timeout->tv_sec < 0 || timeout->tv_nsec < 0 || timeout->tv_nsec >= 1'000'000'000 ) return -static_cast<long>(error::invalid_arg);
    // pre-5.1: narrow into the old layout rather than pass a struct the kernel will misread
    const __futex_old_ts __old{ static_cast<i32>(timeout->tv_sec > 0x7FFF'FFFFll ? 0x7FFF'FFFFll : timeout->tv_sec),
                                static_cast<i32>(timeout->tv_nsec) };
    return micron::syscall(SYS_futex, addr, futex, val, &__old, addr2, val2);
  }
#endif
  return micron::syscall(SYS_futex, addr, futex, val, timeout, addr2, val2);
}

#endif

// Timed retries use one monotonic deadline, including after interrupted waits.
inline bool
__futex_deadline(timespec_t &absolute, const timespec_t &relative) noexcept
{
  if ( relative.tv_sec < 0 || relative.tv_nsec < 0 || relative.tv_nsec >= 1'000'000'000 ) return false;
  if ( micron::clock_gettime(clock_monotonic, absolute) < 0 ) return false;
  absolute.tv_nsec += relative.tv_nsec;
  const bool carry = absolute.tv_nsec >= 1'000'000'000;
  if ( carry ) absolute.tv_nsec -= 1'000'000'000;
  if ( __builtin_add_overflow(absolute.tv_sec, relative.tv_sec, &absolute.tv_sec)
       || __builtin_add_overflow(absolute.tv_sec, static_cast<int>(carry), &absolute.tv_sec) )
    absolute = { 0x7fffffffffffffffLL, 999'999'999 };
  return true;
}

// A single recoverable wait. Callers recheck their predicate after every
// return, including interruptions, value changes and spurious wakeups.
[[nodiscard]] inline int
try_wait_futex(u32 *ptr, u32 expected, timespec_t *timeout = nullptr) noexcept
{
  if ( !ptr ) return -error::invalid_arg;
  if ( atom::load(ptr, static_cast<int>(memory_order_acquire)) != expected ) return 0;
  return static_cast<int>(__futex(ptr, futex_wait | futex_private_flag, expected, timeout, nullptr, 0));
}

template<typename T>
  requires(sizeof(T) == 4)
void
wait_futex(T *ptr, decay_t<T> expected)
{
  while ( atom::load(ptr, (int)memory_order_acquire) == expected ) {
    auto ret = __futex(reinterpret_cast<u32 *>(const_cast<decay_t<T> *>(ptr)), futex_wait | futex_private_flag, static_cast<u32>(expected),
                       nullptr, nullptr, 0);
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
  __futex(reinterpret_cast<u32 *>(ptr), futex_wake | futex_private_flag, cnt, nullptr, nullptr, 0);
}

template<typename T>
  requires(sizeof(T) == 4)
void
wake_futex(T *ptr, int cnt = 1)
{
  __futex(reinterpret_cast<u32 *>(const_cast<decay_t<T> *>(ptr)), futex_wake | futex_private_flag, static_cast<u32>(cnt), nullptr, nullptr,
          0);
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
        auto ret
            = __futex(reinterpret_cast<u32 *>(&__value), futex_wait | futex_private_flag, static_cast<u32>(expected), nullptr, nullptr, 0);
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
