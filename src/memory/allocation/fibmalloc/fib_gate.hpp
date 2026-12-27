// Distributed under the MIT License.
// See LICENSE for details.
#pragma once
#include "config.hpp"
#include "../../../atomic/flag.hpp"
#include "../../../atomic/intrin.hpp"
#include "../../../bits/__pause.hpp"
#if defined(__micron_os_bsd)
#include "../../../bsd/sys/system.hpp"
#else
#include "../../../linux/sys/system.hpp"
#endif
#include "../../../mutex/locks/guard_lock.hpp"
#include "../../../type_traits.hpp"

namespace abc
{
struct __fib_no_lock {
  explicit __fib_no_lock(micron::atomic_flag *) noexcept { }
};

using __fib_lock_guard = micron::conditional_t<__default_multithread_safe, micron::free_guard<>, __fib_no_lock>;

// freeze_sheet and relinquish can borrow a shard while the owner sleeps
// membarrier lets the borrower pay for the hardware fence
// use fences on both sides when the kernel lacks private expedited barriers
class __fib_gate
{
  friend struct __fib_detail_builder;
  static constexpr int private_expedited = 1 << 3, register_expedited = 1 << 4;
  micron::atomic_flag borrowers{};
  u8 active{}, requested{};
  static bool
  supports_expedited() noexcept
  {
    const auto commands = micron::posix::membarrier(0, 0, 0);
    constexpr int needed = register_expedited | private_expedited;
    return commands >= 0 && (commands & needed) == needed;
  }

  const bool expedited = __default_multithread_safe && supports_expedited();

  static bool
  fence_owner() noexcept
  {
    // Registration synchronizes all threads in the process. Defer it until the first
    // exclusive operation and reuse the registration across arenas.
    if ( micron::posix::membarrier(private_expedited, 0, 0) == 0 ) return true;
    return micron::posix::membarrier(register_expedited, 0, 0) == 0 && micron::posix::membarrier(private_expedited, 0, 0) == 0;
  }

  [[gnu::always_inline]] u8
  request_on_entry() noexcept
  {
    micron::atom::store(&active, u8{ 1 }, micron::atomic_release);
    if ( expedited ) [[likely]]
      micron::atom::signal_fence(micron::atomic_seq_cst);
    else
      micron::atom::thread_fence(micron::atomic_seq_cst);
    return micron::atom::load(&requested, micron::atomic_acquire);
  }

  [[gnu::cold, gnu::noinline]] void
  yield_to_borrower() noexcept
  {
    do {
      micron::atom::store(&active, u8{}, micron::atomic_release);
      while ( micron::atom::load(&requested, micron::atomic_acquire) ) __cpu_pause();
    } while ( request_on_entry() );
  }

public:
  class owner
  {
    __fib_gate &g;
    u8 nested{};

  public:
    [[gnu::always_inline]] explicit owner(__fib_gate &gate) noexcept : g(gate)
    {
      if constexpr ( __default_multithread_safe ) {
        // only the outer guard can hand the arena to a waiting borrower
        nested = micron::atom::load(&g.active, micron::atomic_relaxed);
        if ( g.request_on_entry() > nested ) [[unlikely]]
          g.yield_to_borrower();
      }
    }

    [[gnu::always_inline]] ~owner()
    {
      if constexpr ( __default_multithread_safe ) micron::atom::store(&g.active, nested, micron::atomic_release);
    }

    owner(const owner &) = delete;
    owner &operator=(const owner &) = delete;
    owner(owner &&) = delete;
    owner &operator=(owner &&) = delete;
  };

  class exclusive
  {
    __fib_gate &g;
    __fib_lock_guard lock;
    bool acquired{ true };

  public:
    explicit exclusive(__fib_gate &gate) noexcept : g(gate), lock(&g.borrowers)
    {
      if constexpr ( __default_multithread_safe ) {
        micron::atom::store(&g.requested, u8{ 1 }, micron::atomic_release);
        if ( !g.expedited )
          micron::atom::thread_fence(micron::atomic_seq_cst);
        else if ( !fence_owner() ) {
          acquired = false;
          return;
        }
        while ( micron::atom::load(&g.active, micron::atomic_acquire) ) __cpu_pause();
      }
    }

    explicit
    operator bool() const noexcept
    {
      return acquired;
    }

    ~exclusive()
    {
      if constexpr ( __default_multithread_safe ) micron::atom::store(&g.requested, u8{}, micron::atomic_release);
    }

    exclusive(const exclusive &) = delete;
    exclusive &operator=(const exclusive &) = delete;
    exclusive(exclusive &&) = delete;
    exclusive &operator=(exclusive &&) = delete;
  };
};
}      // namespace abc
