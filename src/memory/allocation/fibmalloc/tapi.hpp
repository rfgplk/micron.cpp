// Copyright (c) 2025 David Lucius Severus
//
// Permission is hereby granted, free of charge, to any person obtaining
// a copy of this software and associated documentation files (the
// "Software"), to deal in the Software without restriction, including
// without limitation the rights to use, copy, modify, merge, publish,
// distribute, sublicense, and/or sell copies of the Software, and to
// permit persons to whom the Software is furnished to do so, subject to
// the following conditions:
//
// The above copyright notice and this permission notice shall be
// included in all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
// EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
// NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
// LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
// OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
// WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#pragma once

#include "arena.hpp"

#include "../../../atomic/atomic.hpp"
#include "../../../atomic/flag.hpp"
#include "../../../atomic/intrin.hpp"
#include "../../../bits/__pause.hpp"
#include "../../../bits/__thread_exit_hook.hpp"
#include "../../../mutex/locks.hpp"

// the single threaded profile compiles out the guards

namespace abc
{

alignas(__arena) inline byte __arena_pool_storage[__max_arenas * sizeof(__arena)]{};

inline __arena *__arena_pool[__max_arenas]{};

inline micron::atomic_token<u32> __arena_pool_next{ 0 };

// kernel tid owning each slot
inline micron::atomic_token<i32> __arena_owner[__max_arenas]{};

inline micron::atomic_flag __arena_pool_init_lock{};

inline thread_local __arena *__tls_arena = nullptr;

constexpr static const i32 __arena_slot_free = -1;

// grow the overflow list only when all primary slots are taken
struct __arena_node {
  __arena arena;
  micron::atomic_token<i32> owner{ 0 };
  __arena_node *next = nullptr;
};

inline micron::atomic_token<__arena_node *> __overflow_head{ nullptr };

[[gnu::always_inline]] static inline i32
__this_tid(void) noexcept
{
#if defined(__micron_os_bsd)
  return static_cast<i32>(micron::__thread_id());
#else
  return static_cast<i32>(micron::syscall(SYS_gettid));
#endif
}

// check for a thread that died before running its exit hook
[[gnu::cold]] static inline bool
__owner_alive(i32 tid) noexcept
{
  if ( tid == 0 ) return false;
  // only a missing thread proves that the owner is gone
#if defined(__micron_os_netbsd)
  return micron::syscall(SYS__lwp_kill, tid, 0) != -micron::error::no_process;
#else
  const i32 pid = static_cast<i32>(micron::syscall(SYS_getpid));
#if defined(__micron_os_freebsd)
  return micron::syscall(SYS_thr_kill2, pid, tid, 0) != -micron::error::no_process;
#else
  return micron::syscall(SYS_tgkill, pid, tid, 0) != -micron::error::no_process;
#endif
#endif
}

// the initial thread keeps its slot until process exit
[[gnu::cold]] static inline bool
__is_initial_thread(void) noexcept
{
#if defined(__micron_os_bsd)
  return micron::__initial_thread;
#else
  return __this_tid() == static_cast<i32>(micron::syscall(SYS_getpid));
#endif
}

// return the slot from the exiting thread
inline void
__release_tls_arena(void) noexcept
{
  __arena *a = __tls_arena;
  if ( !a ) return;
  if ( __is_initial_thread() ) {
    a->__maybe_drain();
    return;
  }
  const i32 tid = __this_tid();
  for ( u32 i = 0; i < __max_arenas; ++i ) {
    if ( micron::atom::load(&__arena_pool[i], micron::atomic_acquire) == a ) {
      if ( __arena_owner[i].get(micron::memory_order_acquire) == tid ) {
        a->__release_worker_cache();
        __arena_owner[i].store(__arena_slot_free, micron::memory_order_release);      // available for reuse
      }
      __tls_arena = nullptr;
      return;
    }
  }
  // overflow nodes carry their own owner field
  for ( __arena_node *nd = __overflow_head.get(micron::memory_order_acquire); nd != nullptr; nd = nd->next ) {
    if ( &nd->arena == a ) {
      if ( nd->owner.get(micron::memory_order_acquire) == tid ) {
        a->__release_worker_cache();
        nd->owner.store(__arena_slot_free, micron::memory_order_release);
      }
      break;
    }
  }
  __tls_arena = nullptr;
}

// NOTE: foreign threads also have to release their slots
// a thread local destructor gives us the same hook for pthreads
struct __arena_slot_releaser {
  __arena_slot_releaser() = default;
  __arena_slot_releaser(const __arena_slot_releaser &) = delete;
  __arena_slot_releaser &operator=(const __arena_slot_releaser &) = delete;
  __arena_slot_releaser(__arena_slot_releaser &&) = delete;
  __arena_slot_releaser &operator=(__arena_slot_releaser &&) = delete;

  ~__arena_slot_releaser() noexcept { __release_tls_arena(); }
};

inline thread_local __arena_slot_releaser __arena_releaser_tls{};

// WARNING: the kernel can reuse a tid between the probe and the compare exchange
// check again under the claim lock so another claimant cannot install an owner
// the old owner can still release its slot
inline bool
__reclaim_owner(micron::atomic_token<i32> &slot, i32 expected, i32 tid) noexcept
{
  if ( slot.get(micron::memory_order_acquire) != expected ) return false;
  if ( expected != __arena_slot_free && (expected <= 0 || expected == tid || __owner_alive(expected)) ) return false;
  micron::free_guard<> guard{ &__arena_pool_init_lock };
  if ( expected != __arena_slot_free && __owner_alive(expected) ) return false;
  return slot.compare_exchange_strong(expected, tid, micron::memory_order_acq_rel, micron::memory_order_acquire);
}

// first allocation on this thread
[[gnu::cold, gnu::noinline]] inline __arena *
__claim_arena_slow(void) noexcept
{
  if constexpr ( !__default_multithread_safe ) {
    // Keep the inspection roots valid without claiming a slot or installing an exit hook.
    auto *a = new (__arena_pool_storage) __arena();
    __arena_pool[0] = a;
    __arena_owner[0].store(__this_tid(), micron::memory_order_relaxed);
    __arena_pool_next.store(1, micron::memory_order_release);
    __tls_arena = a;
    return a;
  }

  if ( !micron::atom::load(&micron::__thread_exit_hook, micron::atomic_relaxed) ) {
    decltype(micron::__thread_exit_hook) empty = nullptr;
    micron::atom::compare_exchange(&micron::__thread_exit_hook, &empty, &__release_tls_arena, false, micron::atomic_release,
                                   micron::atomic_relaxed);
  }

  const i32 tid = __this_tid();

  {
    const u32 n = __arena_pool_next.get(micron::memory_order_acquire);
    const u32 lim = n > __max_arenas ? __max_arenas : n;
    for ( u32 i = 0; i < lim; ++i ) {
      if ( __reclaim_owner(__arena_owner[i], __arena_slot_free, tid) ) {
        __arena *a = micron::atom::load(&__arena_pool[i], micron::atomic_acquire);
        a->__adopt_worker();
        __tls_arena = a;
        return a;
      }
    }
  }

  // reclaim slots left behind by threads that missed the exit hook
  {
    const u32 n = __arena_pool_next.get(micron::memory_order_acquire);
    const u32 lim = n > __max_arenas ? __max_arenas : n;
    for ( u32 i = 0; i < lim; ++i ) {
      __arena *a = micron::atom::load(&__arena_pool[i], micron::atomic_acquire);
      if ( !a ) continue;
      i32 owner = __arena_owner[i].get(micron::memory_order_acquire);
      if ( __reclaim_owner(__arena_owner[i], owner, tid) ) {
        a->__adopt_worker();
        __tls_arena = a;
        return a;
      }
    }
  }

  u32 cur = __arena_pool_next.get(micron::memory_order_acquire);
  while ( cur < __max_arenas ) {
    if ( __arena_pool_next.compare_exchange_strong(cur, cur + 1, micron::memory_order_acq_rel, micron::memory_order_acquire) ) {
      __arena *a = new (&__arena_pool_storage[cur * sizeof(__arena)]) __arena();
      micron::atom::store(&__arena_pool[cur], a, micron::atomic_release);
      __arena_owner[cur].store(tid, micron::memory_order_release);
      __tls_arena = a;
      return a;
    }
  }

  for ( __arena_node *nd = __overflow_head.get(micron::memory_order_acquire); nd != nullptr; nd = nd->next ) {
    i32 owner = nd->owner.get(micron::memory_order_acquire);
    if ( __reclaim_owner(nd->owner, owner, tid) ) {
      nd->arena.__adopt_worker();
      __tls_arena = &nd->arena;
      return &nd->arena;
    }
  }

  auto *mem = __fib_map_metadata<__arena_node>();
  if ( !mem ) return nullptr;
  __arena_node *node = new (mem) __arena_node();
  node->owner.store(tid, micron::memory_order_release);
  node->next = __overflow_head.get(micron::memory_order_acquire);
  while ( !__overflow_head.compare_exchange_weak(node->next, node, micron::memory_order_acq_rel, micron::memory_order_acquire) ) {
  }
  __tls_arena = &node->arena;
  return &node->arena;
}

[[gnu::always_inline]] static inline __arena *
__current_arena(void) noexcept
{
  __arena *a = __tls_arena;
  if ( a ) [[likely]] {
    a->__poll_remote();
    return a;
  }
  a = __claim_arena_slow();
  if ( !a ) return nullptr;
  if constexpr ( __default_multithread_safe )
    static_cast<void>(&__arena_releaser_tls);      // WARNING: registering the destructor can itself allocate
  return a;
}

// NOTE: micron frees the thread arguments after the exit hook has returned the slot
[[gnu::always_inline]] static inline __arena *
__free_arena(void) noexcept
{
  if constexpr ( !__default_multithread_safe ) return __current_arena();
  auto *a = __tls_arena;
  if ( a ) [[likely]]
    a->__poll_remote();
  return a;
}

#if defined(MICRON_MEMTRACE) && defined(__micron_compiler_gcc)
[[gnu::noipa]] static inline micron::__chunk<byte>
#elif defined(MICRON_MEMTRACE)
[[gnu::noinline]] static inline micron::__chunk<byte>
#else
[[gnu::always_inline]] static inline micron::__chunk<byte>
#endif
__worker_alloc(usize size) noexcept
{
  if ( auto *a = __current_arena() ) return a->push(size);
  return {};
}

[[gnu::noinline]] static inline bool
__route_dealloc_slow(__arena *me, byte *p, usize sz) noexcept
{
  auto *range = __fib_lookup(p);
  if ( !range ) return false;
  __arena *owner = range->owner;
  if constexpr ( __default_enforce_provenance || __fib_doctor )
    if ( !owner->is_valid_block(micron::ptr_cast<addr_t *>(p)) ) return false;
  if ( owner == me ) [[likely]]
    return me->__pop_known(p, sz, range);
  if constexpr ( !__default_multithread_safe ) return false;
  // spill into the run bitmap if the owner ring is full
  ABC_DOCTOR(if ( !doctor::admit_remote(p, sz, false) ) return false;)
  if ( !owner->__remote_push(p, sz, range) ) return false;
  if ( me ) me->__posted_remote();
  return true;
}

[[gnu::always_inline]] static inline bool
__route_dealloc(byte *p, usize sz) noexcept
{
  __arena *me = __free_arena();
  if ( !me ) [[unlikely]]
    return __route_dealloc_slow(nullptr, p, sz);
  __fib_gate::owner access{ me->__gate };
  if ( me->__hot_pop(p) ) [[likely]]
    return true;
  if ( me->__hint_pop(p) ) return true;
  return __route_dealloc_slow(me, p, sz);
}

[[gnu::always_inline]] static inline bool
__route_retire(byte *p) noexcept
{
  __arena *me = __free_arena();
  if constexpr ( !__default_multithread_safe ) return me && me->ts_pop(p);
  __arena *owner = __owner_of(p);
  if ( !owner ) return false;
  if constexpr ( __default_enforce_provenance || __fib_doctor )
    if ( !owner->is_valid_block(micron::ptr_cast<addr_t *>(p)) ) return false;
  if ( owner == me ) [[likely]]
    return me->ts_pop(p);
  ABC_DOCTOR(if ( !doctor::admit_remote(p, 0, true) ) return false;)
  return owner->__remote_push(p, __remote_tombstone_size);
}

[[gnu::always_inline]] static inline __arena *
__query_arena(const void *p) noexcept
{
  if constexpr ( !__default_multithread_safe ) {
    static_cast<void>(p);
    return __current_arena();
  } else {
    __arena *owner = __owner_of(p);
    return owner ? owner : __current_arena();
  }
}

template<typename Fn>
[[gnu::always_inline]] static inline void
__for_each_live_arena(Fn &&fn) noexcept
{
  if constexpr ( !__default_multithread_safe ) {
    if ( auto *a = __tls_arena; a ) fn(*a);
    return;
  }
  const u32 n = __arena_pool_next.get(micron::memory_order_acquire);
  const u32 lim = n > __max_arenas ? __max_arenas : n;
  for ( u32 i = 0; i < lim; ++i ) {
    if ( auto *a = micron::atom::load(&__arena_pool[i], micron::atomic_acquire); a ) fn(*a);
  }
  for ( __arena_node *nd = __overflow_head.get(micron::memory_order_acquire); nd != nullptr; nd = nd->next ) fn(nd->arena);
}

[[nodiscard]] inline bool
warmup() noexcept
{
  auto *a = __current_arena();
  return a && a->boot();
}

// keep the boot hook for older startup files
// other callers get an arena on first use
extern "C" [[gnu::used, gnu::retain]] inline void
__boot_abcmalloc(void) noexcept
{
  static_cast<void>(warmup());
}

};      // namespace abc
