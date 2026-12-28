//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__arch.hpp"
#if defined(__micron_arch_wasm32)
#error "micron: stack switching is unavailable in WebAssembly; stackful tasks are deferred"
#else

#include "../../bits/__abc_mt.hpp"      // autofires MICRON_ABC_MT; must precede abcmalloc

#include "../../atomic/atomic.hpp"
#include "../../defs.hpp"
#include "../../new.hpp"
#include "../../types.hpp"

#include "../../bits/__ar.hpp"
#include "../../queue/static_mpmc.hpp"
#include "fiber_stack.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// stackful cactus fiber
//
// fiber is a schedulable execution context that runs on its own contiguous stack segment
// can be suspended at any point (including inside arbitrary blocking code)
//
// the fiber control block (FCB) is embedded at the top of its own stack region (highest address)

namespace micron
{
namespace fiber
{

#if defined(__micron_sanitize_asan)
extern "C" void __sanitizer_start_switch_fiber(void **, const void *, usize);
extern "C" void __sanitizer_finish_switch_fiber(void *, const void **, usize *);
extern "C" void __asan_unpoison_memory_region(const volatile void *, usize);
#endif

enum class fiber_state : u32 { fresh = 0, running, suspended, done };

struct alignas(64) fiber {
  ar::__fiber_ctx ctx;                   // this fiber's saved register context (resume point)
  ar::__fiber_ctx *link = nullptr;       // where to swap on suspend/finish (host worker's scheduler ctx)
  __region region;                       // backing stack run (FCB is embedded inside it)
  byte *frame_sp = nullptr;              // coroutine-frame bump cursor (M3)
  fiber *parent = nullptr;               // cactus spine link
  void (*entry)(fiber *) = nullptr;      // user entry, invoked by __micron_fiber_enter
  void *arg = nullptr;                   // user arg
  void *coro = nullptr;                  // NOTE: active continuation loop on a dispatch fiber
  micron::atomic_token<u32> state{ static_cast<u32>(fiber_state::fresh) };
  micron::atomic_token<u32> refs{ 1 };
  i32 owner_worker = -1;           // micthread::self() of the allocating worker (cross-worker free routing)
  bool escaped = false;            // an exception escaped entry(); the engine (cl_sched __run) fails fast on it
  fiber *free_next = nullptr;      // per-worker recycle free-list link
#if defined(__micron_sanitize_asan)
  const void *__host_base = nullptr;
  usize __host_size = 0;
  bool __discard = false;
#endif
};

// host-worker TLS
inline thread_local ar::__fiber_ctx __worker_sched_ctx{};
inline thread_local fiber *__current_fiber = nullptr;

// kernel tid, fetched once per thread now
inline thread_local i32 __cached_tid = -1;

[[gnu::always_inline]] inline i32
__self_tid() noexcept
{
  i32 t = __cached_tid;
  if ( t < 0 ) [[unlikely]]
    t = __cached_tid = static_cast<i32>(micthread::self());
  return t;
}

// per-worker recycle free-list, keyed by size class
inline thread_local fiber *__seg_freelist[__seg_class_count] = {};

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// cross-worker segment pool

inline constexpr usize __seg_pool_cap = 64;      // per class; must stay a power of two

using __seg_pool_t = micron::static_mpmc<fiber *, __seg_pool_cap>;

inline __seg_pool_t __seg_pool[__seg_class_count]{};

[[noreturn, gnu::always_inline]] inline void
__exit_stack(fiber *f) noexcept
{
#if defined(__micron_sanitize_asan)
  __sanitizer_start_switch_fiber(nullptr, f->__host_base, f->__host_size);
#endif
  ar::__micron_swap_context(&f->ctx, f->link);
  __builtin_unreachable();
}

[[gnu::always_inline]] inline void
__park(fiber *f) noexcept
{
#if defined(__micron_sanitize_asan)
  void *fake = nullptr;
  __sanitizer_start_switch_fiber(&fake, f->__host_base, f->__host_size);
#endif
  ar::__micron_swap_context(&f->ctx, f->link);
#if defined(__micron_sanitize_asan)
  __sanitizer_finish_switch_fiber(fake, &f->__host_base, &f->__host_size);
  if ( f->__discard ) __exit_stack(f);
#endif
}

[[noreturn]] inline void
__micron_fiber_enter(void *p) noexcept
{
  fiber *f = static_cast<fiber *>(p);
#if defined(__micron_sanitize_asan)
  __sanitizer_finish_switch_fiber(nullptr, &f->__host_base, &f->__host_size);
#endif
  f->state.store(static_cast<u32>(fiber_state::running), micron::memory_order_relaxed);
#if !defined(__micron_freestanding) || defined(__micron_eh)
  try {
    f->entry(f);
  } catch ( ... ) {
    f->escaped = true;      // an exception escaped the noexcept coroutine chain; cl_sched __run fails fast on it
  }
#else
  f->entry(f);
#endif
  f->state.store(static_cast<u32>(fiber_state::done), micron::memory_order_release);
  __exit_stack(f);
}

// create a fiber that will run entry(fcb) on a fresh (or recycled) guard-paged stack segment.
[[nodiscard]] inline fiber *
create_fiber(void (*entry)(fiber *), void *arg, usize stack_size = static_cast<usize>(micro_stack_size), fiber *parent = nullptr) noexcept
{
  if ( entry == nullptr ) return nullptr;
  const u32 cls = __seg_class_for(stack_size);
  fiber *f = nullptr;

  if ( __seg_freelist[cls] != nullptr ) {      // recycle a same-class FCB+region
    f = __seg_freelist[cls];
    __seg_freelist[cls] = f->free_next;
  } else if ( (f = __seg_pool[cls].pop()) != nullptr ) {
    // recycled
  } else {
    __region reg;
    if ( !__carve_region(reg, cls) ) return nullptr;
    // embed the FCB at the top of the C-stack region, cache-line aligned
    const usize fcb_addr = (reinterpret_cast<usize>(reg.stack_top) - sizeof(fiber)) & ~static_cast<usize>(63);
    f = reinterpret_cast<fiber *>(fcb_addr);
    new (static_cast<void *>(f)) fiber();
    f->region = reg;
  }

  // execution stack top sits just below the embedded FCB (16-aligned)
  byte *stack_top = reinterpret_cast<byte *>(reinterpret_cast<usize>(f) & ~static_cast<usize>(15));

  f->link = &__worker_sched_ctx;
  f->parent = parent;
  f->entry = entry;
  f->arg = arg;
  f->coro = nullptr;
  f->frame_sp = f->region.frame_base;                  // coroutine-frame arena bump cursor (grows up)
  f->refs.store(1, micron::memory_order_relaxed);      // execution holds the initial ref
  f->owner_worker = __self_tid();
  f->escaped = false;
  f->free_next = nullptr;
  // relaxed: the fiber is unpublished until the creating thread resumes or hands it off
  f->state.store(static_cast<u32>(fiber_state::fresh), micron::memory_order_relaxed);

  ar::make_context(&f->ctx, stack_top, &__micron_fiber_enter, f);
  return f;
}

// run f from the current (host) context; returns when f suspends or finishes.
[[gnu::always_inline]] inline void
resume(fiber *f, ar::__fiber_ctx *host = &__worker_sched_ctx) noexcept
{
  if ( !f ) return;
  const u32 state = f->state.get(micron::memory_order_relaxed);
  if ( state == static_cast<u32>(fiber_state::done) ) return;
  if ( state == static_cast<u32>(fiber_state::suspended) )
    f->state.store(static_cast<u32>(fiber_state::running), micron::memory_order_relaxed);
  fiber *prev = __current_fiber;
  if ( prev == f ) __builtin_trap();
  // NOTE: a nested resume must leave the outer scheduler context intact
  if ( prev && host == &__worker_sched_ctx ) host = &prev->ctx;
  f->link = host;
  __current_fiber = f;
#if defined(__micron_sanitize_asan)
  void *fake = nullptr;
  __sanitizer_start_switch_fiber(&fake, f->region.stack_base, static_cast<usize>(reinterpret_cast<byte *>(f) - f->region.stack_base));
#endif
  ar::__micron_swap_context(host, &f->ctx);
#if defined(__micron_sanitize_asan)
  __sanitizer_finish_switch_fiber(fake, nullptr, nullptr);
#endif
  __current_fiber = prev;
}

[[gnu::always_inline]] inline void
suspend_to_scheduler() noexcept
{
  fiber *f = __current_fiber;
  f->state.store(static_cast<u32>(fiber_state::suspended), micron::memory_order_release);
  __park(f);
}

// the currently-running fiber on this worker (nullptr if none).
[[gnu::always_inline]] inline fiber *
current() noexcept
{
  return __current_fiber;
}

inline void
__finalize_fiber(fiber *f) noexcept
{
  if ( f->owner_worker == __self_tid() ) {
    f->free_next = __seg_freelist[f->region.cls];
    __seg_freelist[f->region.cls] = f;      // keep the FCB constructed for reuse
    return;
  }
  if ( __seg_pool[f->region.cls].push(f) ) return;
  __region reg = f->region;
  f->~fiber();
  __release_region(reg);
}

[[gnu::always_inline]] inline void
__drop_ref(fiber *f) noexcept
{
  // acq_rel so the release pairs with the acquire that observes refs==0 -> all prior frame writes are visible
  if ( f->refs.sub_fetch(1, micron::memory_order_acq_rel) == 0 ) __finalize_fiber(f);
}

// The promise allocation hook gets only the size. Clang can use aligned
// vector stores for 32- or 64-byte frame locals even when its default
// __BIGGEST_ALIGNMENT__ is 16. Cover micron's widest SIMD and cache-line types.
#if __micron_biggest_alignment < 64
inline constexpr usize __frame_align = usize{ 64 };
#else
inline constexpr usize __frame_align = usize{ __BIGGEST_ALIGNMENT__ };
#endif
inline constexpr usize __frame_hdr = __frame_align;

[[gnu::always_inline]] inline usize
__frame_round(usize n) noexcept
{
  return (n + (__frame_align - 1)) & ~(__frame_align - 1);
}

// over-allocate and hand back an aligned interior pointer
[[gnu::always_inline]] inline void *
__frame_alloc_heap(usize need, usize align = __frame_align) noexcept
{
  if ( need > static_cast<usize>(-1) - (align - 1) ) return nullptr;
  byte *raw = static_cast<byte *>(micron::__alloc(need + align - 1));
  if ( raw == nullptr ) return nullptr;
  byte *h = reinterpret_cast<byte *>((reinterpret_cast<usize>(raw + __frame_hdr) + (align - 1)) & ~(align - 1));
  *micron::ptr_cast<fiber **>(h - __frame_hdr) = nullptr;
  *micron::ptr_cast<byte **>(h - __frame_hdr + sizeof(void *)) = raw;
  return h;
}

[[gnu::always_inline]] inline void *
__frame_alloc_aligned(usize n, usize align) noexcept
{
  if ( n > static_cast<usize>(-1) - __frame_hdr - (__frame_align - 1) || !align || (align & (align - 1)) ) [[unlikely]]
    return nullptr;
  if ( align < __frame_align ) align = __frame_align;
  fiber *f = __current_fiber;
  const usize need = __frame_hdr + __frame_round(n);
  if ( f == nullptr ) return __frame_alloc_heap(need, align);
  const usize remaining = static_cast<usize>(f->region.frame_limit - f->frame_sp);
  const usize pad = (0u - reinterpret_cast<usize>(f->frame_sp) - __frame_hdr) & (align - 1);
  if ( pad > remaining || need > remaining - pad ) [[unlikely]]
    return __frame_alloc_heap(need, align);
  byte *h = f->frame_sp + pad;
  *micron::ptr_cast<fiber **>(h) = f;
  *micron::ptr_cast<byte **>(h + sizeof(void *)) = f->frame_sp;
  f->frame_sp = h + need;
  f->refs.fetch_add(1, micron::memory_order_relaxed);
  return h + __frame_hdr;
}

[[gnu::always_inline]] inline void *
__frame_alloc(usize n) noexcept
{
  return __frame_alloc_aligned(n, __frame_align);
}

[[gnu::always_inline]] inline void
__frame_free(void *p, usize n) noexcept
{
  if ( p == nullptr ) return;
  byte *h = reinterpret_cast<byte *>(p) - __frame_hdr;
  fiber *owner = *micron::ptr_cast<fiber **>(h);
  if ( owner == nullptr ) {
    micron::__free(*micron::ptr_cast<byte **>(h + sizeof(void *)));
    return;
  }
  if ( owner == __current_fiber && h + __frame_hdr + __frame_round(n) == owner->frame_sp )
    owner->frame_sp = *micron::ptr_cast<byte **>(h + sizeof(void *));
  __drop_ref(owner);
}

inline void
destroy_fiber(fiber *f) noexcept
{
  if ( f == nullptr ) return;
#if defined(__micron_sanitize_asan)
  if ( f->state.get(micron::memory_order_relaxed) == static_cast<u32>(fiber_state::suspended) ) {
    // NOTE: release the saved fake stack from the parked context without running user code
    f->__discard = true;
    resume(f);
    f->__discard = false;
    __asan_unpoison_memory_region(f->region.stack_base, static_cast<usize>(reinterpret_cast<byte *>(f) - f->region.stack_base));
  }
#endif
  __drop_ref(f);
}

inline void
drain_freelist() noexcept
{
  for ( u32 c = 0; c < __seg_class_count; ++c ) {
    fiber *f = __seg_freelist[c];
    __seg_freelist[c] = nullptr;
    while ( f != nullptr ) {
      fiber *nx = f->free_next;
      __region reg = f->region;
      f->~fiber();
      __release_region(reg);
      f = nx;
    }
  }
}

inline void
drain_seg_pool() noexcept
{
  for ( u32 c = 0; c < __seg_class_count; ++c )
    __seg_pool[c].drain([](fiber *f) {
      __region reg = f->region;
      f->~fiber();
      __release_region(reg);
    });
}

};      // namespace fiber
};      // namespace micron

#endif
