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

#include "fib_region.hpp"

#if defined(FIBMALLOC_LEGACY_SHEETS)
#include "__sys.hpp"
#include "va_reserve.hpp"
#include "../../../atomic/atomic.hpp"
#include "../../../atomic/intrin.hpp"
#include "../../../types.hpp"
#endif

namespace abc
{

#if defined(FIBMALLOC_LEGACY_SHEETS)

constexpr static const usize __num_blocks = __va_reservation_size >> __sheet_align_log2;

inline __arena *__block_owner_table[__num_blocks]{};

[[gnu::always_inline]] inline u64
__block_index(const void *p) noexcept
{
  addr_t *base = __va_base.get(micron::memory_order_relaxed);
  return (reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(base)) >> __sheet_align_log2;
}

struct __oor_sheet {
  uintptr_t lo;
  uintptr_t hi;      // exclusive end
  __arena *owner;
  __oor_sheet *next;
};

inline micron::atomic_token<__oor_sheet *> __oor_head{ nullptr };
inline micron::atomic_token<u32> __oor_live{ 0 };      // skip the walk when no sheets are registered

inline void
__oor_insert(__arena *arena, const void *base, usize len) noexcept
{
  const uintptr_t lo = reinterpret_cast<uintptr_t>(base);
  const uintptr_t hi = lo + len;
  for ( __oor_sheet *n = __oor_head.get(micron::memory_order_acquire); n != nullptr; n = n->next ) {
    if ( n->lo != lo || n->hi != hi ) continue;
    __arena *expect = nullptr;
    if ( micron::atom::compare_exchange(&n->owner, &expect, arena, false, micron::atomic_acq_rel, micron::atomic_acquire) ) {
      __oor_live.fetch_add(1, micron::memory_order_acq_rel);
      return;
    }
  }
  byte *mem = micron::sys_allocator<byte>::alloc(sizeof(__oor_sheet));
  if ( !mem ) [[unlikely]]
    return;      // fall back to a walk for this sheet
  __oor_sheet *n = new (mem) __oor_sheet{ lo, hi, arena, nullptr };
  n->next = __oor_head.get(micron::memory_order_acquire);
  while ( !__oor_head.compare_exchange_weak(n->next, n, micron::memory_order_acq_rel, micron::memory_order_acquire) ) {
  }
  __oor_live.fetch_add(1, micron::memory_order_acq_rel);
}

inline void
__oor_retire(const void *base, usize len) noexcept
{
  if ( __oor_live.get(micron::memory_order_acquire) == 0 ) return;
  const uintptr_t lo = reinterpret_cast<uintptr_t>(base);
  for ( __oor_sheet *n = __oor_head.get(micron::memory_order_acquire); n != nullptr; n = n->next ) {
    if ( n->lo == lo && n->hi == lo + len && micron::atom::load(&n->owner, micron::atomic_acquire) != nullptr ) {
      micron::atom::store(&n->owner, static_cast<__arena *>(nullptr), micron::atomic_release);
      __oor_live.sub_fetch(1, micron::memory_order_acq_rel);
      return;
    }
  }
}

[[gnu::cold, gnu::noinline]] inline __arena *
__oor_owner_of(const void *p) noexcept
{
  if ( __oor_live.get(micron::memory_order_acquire) == 0 ) return nullptr;
  const uintptr_t a = reinterpret_cast<uintptr_t>(p);
  for ( __oor_sheet *n = __oor_head.get(micron::memory_order_acquire); n != nullptr; n = n->next ) {
    // a newer retired mapping can overlap a reused address
    if ( a >= n->lo && a < n->hi )
      if ( auto *owner = micron::atom::load(&n->owner, micron::atomic_acquire) ) return owner;
  }
  return nullptr;
}

inline void
__sheet_register(__arena *arena, const void *base, usize len) noexcept
{
  if ( !__va_contains(base) ) {
    __oor_insert(arena, base, len);
    return;
  }
  const u64 first = __block_index(base);
  const usize blocks = (len + __sheet_align_mask) >> __sheet_align_log2;
  for ( usize i = 0; i < blocks; ++i ) {
    micron::atom::store(&__block_owner_table[first + i], arena, micron::atomic_release);
  }
}

inline void
__sheet_unregister(const void *base, usize len) noexcept
{
  if ( !__va_contains(base) ) {
    __oor_retire(base, len);
    return;
  }
  const u64 first = __block_index(base);
  const usize blocks = (len + __sheet_align_mask) >> __sheet_align_log2;
  for ( usize i = 0; i < blocks; ++i ) {
    micron::atom::store(&__block_owner_table[first + i], static_cast<__arena *>(nullptr), micron::atomic_release);
  }
}

#endif

[[gnu::always_inline]] inline __arena *
__owner_of(const void *p) noexcept
{
  if ( auto *r = __fib_lookup(p) ) return r->owner;
#if defined(FIBMALLOC_LEGACY_SHEETS)
  if ( !__va_contains(p) ) [[unlikely]]
    return __oor_owner_of(p);
  return micron::atom::load(&__block_owner_table[__block_index(p)], micron::atomic_acquire);
#else
  return nullptr;
#endif
}

};      // namespace abc
