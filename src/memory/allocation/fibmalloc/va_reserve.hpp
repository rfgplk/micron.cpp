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

#include "fib_gate.hpp"
#include "../../../atomic/atomic.hpp"
#include "../../../atomic/flag.hpp"
#include "../../../memory/mman.hpp"
#include "../../../memory/mmap_bits.hpp"
#include "../../../types.hpp"

namespace abc
{

#if defined(__micron_os_bsd)
constexpr static const i32 __map_noreserve_flag = 0;
#else
constexpr static const i32 __map_noreserve_flag = micron::map_noreserve;
#endif
#if defined(__micron_os_netbsd)
constexpr static const i32 __fib_reservation_prot = micron::prot_reserve;
#else
constexpr static const i32 __fib_reservation_prot = micron::prot_none;
#endif

inline micron::atomic_token<addr_t *> __va_base{ nullptr };      // null until the reservation succeeds
inline micron::atomic_token<u64> __va_offset{ 0 };               // next unused byte
inline micron::atomic_flag __va_init_lock{};                     // serialize the first mapping

struct __va_free_run {
  u64 off;           // byte offset from the base
  u32 granules;      // length in sheet granules
};

inline __va_free_run __va_free_runs[__va_free_cap]{};
inline usize __va_free_count{ 0 };
inline u32 __va_window_slots[__va_free_granules]{};
inline usize __va_window_count{};
inline micron::atomic_flag __va_free_lock{};

[[gnu::cold, gnu::noinline]] inline addr_t *
__va_reserve_once() noexcept
{
  addr_t *base = __va_base.get(micron::memory_order_acquire);
  if ( base ) return base;

  // another thread may have published the reservation while we waited
  __fib_lock_guard guard{ &__va_init_lock };
  base = __va_base.get(micron::memory_order_relaxed);
  if ( base ) return base;

  base = micron::mmap(nullptr, __va_reservation_size + __sheet_align, __fib_reservation_prot,
                      micron::map_private | micron::map_anonymous | __map_noreserve_flag, -1, 0);
  if ( micron::mmap_failed(base) || !base ) {
    return nullptr;
  }
  const auto addr = reinterpret_cast<uintptr_t>(base);
  const auto padding = (-addr) & __sheet_align_mask;
  if ( padding ) micron::munmap(base, padding);
  base = reinterpret_cast<addr_t *>(addr + padding);
  micron::munmap(reinterpret_cast<addr_t *>(addr + padding + __va_reservation_size), __sheet_align - padding);
  __va_base.store(base, micron::memory_order_release);
  return base;
}

// replace the inaccessible range with anonymous writable pages
[[gnu::always_inline]] inline addr_t *
__va_commit(addr_t *slot, usize rounded) noexcept
{
  addr_t *got = micron::mmap(slot, rounded, micron::prot_read | micron::prot_write,
                             micron::map_private | micron::map_anonymous | micron::map_fixed, -1, 0);
  if ( micron::mmap_failed(got) || got != slot ) [[unlikely]]
    return nullptr;
  return slot;
}

constexpr static const u64 __va_bump_fail = ~static_cast<u64>(0);

[[gnu::always_inline]] inline u64
__va_bump(usize rounded) noexcept
{
  u64 off = __va_offset.get(micron::memory_order_acquire);
  for ( ;; ) {
    if ( off + rounded > __va_reservation_size ) [[unlikely]]
      return __va_bump_fail;
    if constexpr ( !__default_multithread_safe ) {
      __va_offset.store(off + rounded, micron::memory_order_relaxed);
      return off;
    }
    if ( __va_offset.compare_exchange_weak(off, off + rounded, micron::memory_order_acq_rel, micron::memory_order_acquire) ) return off;
  }
}

inline u64
__va_reuse(u32 want) noexcept
{
  constexpr usize __none = ~static_cast<usize>(0);
  __fib_lock_guard guard{ &__va_free_lock };
  if ( want == 1 && __va_window_count ) return u64(__va_window_slots[--__va_window_count]) << __sheet_align_log2;
  usize best = __none;
  for ( usize i = __va_free_count; i-- > 0; ) {
    const u32 g = __va_free_runs[i].granules;
    if ( g < want ) continue;
    if ( best == __none || g < __va_free_runs[best].granules ) best = i;
    if ( g == want ) break;      // exact fit
  }
  if ( best == __none ) return __va_bump_fail;
  const u64 off = __va_free_runs[best].off;
  const u32 g = __va_free_runs[best].granules;
  if ( g > want ) {      // take the head and keep the remaining run
    __va_free_runs[best].off = off + (static_cast<u64>(want) << __sheet_align_log2);
    __va_free_runs[best].granules = g - want;
  } else {
    __va_free_runs[best] = __va_free_runs[--__va_free_count];
  }
  return off;
}

inline addr_t *
__va_carve(usize bytes) noexcept
{
  addr_t *base = __va_base.get(micron::memory_order_acquire);
  if ( !base ) [[unlikely]] {
    base = __va_reserve_once();
    if ( !base ) return nullptr;
  }

  const usize rounded = (bytes + __sheet_align_mask) & ~__sheet_align_mask;
  const u32 want = static_cast<u32>(rounded >> __sheet_align_log2);

  const u64 reuse_off = __va_reuse(want);
  if ( reuse_off != __va_bump_fail ) {
    addr_t *slot = reinterpret_cast<addr_t *>(reinterpret_cast<uintptr_t>(base) + reuse_off);
    if ( addr_t *got = __va_commit(slot, rounded); got ) [[likely]]
      return got;
    // BUG: a failed remap loses this run from the free list
  }

  const u64 off = __va_bump(rounded);
  if ( off == __va_bump_fail ) [[unlikely]]
    return nullptr;      // reservation exhausted

  return __va_commit(reinterpret_cast<addr_t *>(reinterpret_cast<uintptr_t>(base) + off), rounded);
}

inline addr_t *
__va_carve_reserved(usize bytes) noexcept
{
  addr_t *base = __va_base.get(micron::memory_order_acquire);
  if ( !base ) [[unlikely]] {
    base = __va_reserve_once();
    if ( !base ) return nullptr;
  }

  const usize rounded = (bytes + __sheet_align_mask) & ~__sheet_align_mask;
  const u32 want = static_cast<u32>(rounded >> __sheet_align_log2);

  const u64 reuse_off = __va_reuse(want);
  if ( reuse_off != __va_bump_fail ) return reinterpret_cast<addr_t *>(reinterpret_cast<uintptr_t>(base) + reuse_off);

  const u64 off = __va_bump(rounded);
  if ( off == __va_bump_fail ) [[unlikely]]
    return nullptr;      // reservation exhausted
  return reinterpret_cast<addr_t *>(reinterpret_cast<uintptr_t>(base) + off);
}

inline void
__va_release(addr_t *slot, usize bytes) noexcept
{
  if ( !slot ) return;
  addr_t *base = __va_base.get(micron::memory_order_relaxed);
  if ( !base ) return;
  const uintptr_t si = reinterpret_cast<uintptr_t>(slot);
  const uintptr_t bi = reinterpret_cast<uintptr_t>(base);
  if ( si < bi || si >= bi + __va_reservation_size ) [[unlikely]]
    return;      // outside the reservation
  const usize rounded = (bytes + __sheet_align_mask) & ~__sheet_align_mask;
  // drop the physical pages and keep the addresses reserved
  if ( micron::mmap(slot, rounded, __fib_reservation_prot,
                    micron::map_private | micron::map_anonymous | micron::map_fixed | __map_noreserve_flag, -1, 0)
       != slot )
    return;
  const u64 off = static_cast<u64>(si - bi);
  const u32 granules = static_cast<u32>(rounded >> __sheet_align_log2);
  __fib_lock_guard guard{ &__va_free_lock };
  if ( granules == 1 ) {
    __va_window_slots[__va_window_count++] = static_cast<u32>(off >> __sheet_align_log2);
    return;
  }
  if ( __va_free_count < __va_free_cap ) __va_free_runs[__va_free_count++] = __va_free_run{ off, granules };
}

[[gnu::always_inline]] inline bool
__va_contains(const void *p) noexcept
{
  addr_t *base = __va_base.get(micron::memory_order_relaxed);
  if ( !base ) return false;
  const uintptr_t pi = reinterpret_cast<uintptr_t>(p);
  const uintptr_t bi = reinterpret_cast<uintptr_t>(base);
  return pi >= bi && pi < bi + __va_reservation_size;
}

};      // namespace abc
