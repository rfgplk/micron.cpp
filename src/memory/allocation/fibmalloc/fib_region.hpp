// Distributed under the MIT License.
// See LICENSE for details.
#pragma once

#include "fib_tree.hpp"
#include "va_reserve.hpp"
#include "../../../atomic/intrin.hpp"
#include "../../../math/arith.hpp"
#include "../../../memory/addr.hpp"
#include "../../../memory/placement_new.hpp"

namespace abc
{

class __arena;

struct __fib_region {
  __arena *owner{};
  byte *base{};
  usize bytes{}, reservation{};
  bool direct{}, frozen{}, outside{};
};

inline __fib_region *__fib_regions[__va_free_granules]{};

inline void *
__fib_map(usize len, int prot) noexcept
{
  auto *p = micron::mmap(nullptr, len, prot, micron::map_private | micron::map_anonymous, -1, 0);
  return micron::mmap_failed(p) ? nullptr : p;
}

inline void
__fib_unmap(void *p, usize bytes) noexcept
{
  micron::munmap(reinterpret_cast<addr_t *>(p), bytes);
}

// place the guard flush against the metadata even when the last page is partial
template<class T>
inline T *
__fib_map_metadata() noexcept
{
  static_assert(__system_pagesize % alignof(T) == 0);
  if constexpr ( !__default_guard_arena_metadata ) return static_cast<T *>(__fib_map(sizeof(T), micron::prot_read | micron::prot_write));
  constexpr usize rounded = (sizeof(T) + __system_pagesize - 1) & ~(__system_pagesize - 1);
  auto *base = static_cast<byte *>(__fib_map(rounded + __system_pagesize, micron::prot_read | micron::prot_write));
  if ( !base ) return nullptr;
  if ( micron::mprotect(base + rounded, __system_pagesize, micron::prot_none) != 0 ) {
    __fib_unmap(base, rounded + __system_pagesize);
    return nullptr;
  }
  return micron::ptr_cast<T *>(base + (rounded - sizeof(T)));
}

template<class T>
inline void
__fib_unmap_metadata(T *p) noexcept
{
  if constexpr ( __default_guard_arena_metadata ) {
    constexpr usize rounded = (sizeof(T) + __system_pagesize - 1) & ~(__system_pagesize - 1);
    __fib_unmap(reinterpret_cast<byte *>(p) - (rounded - sizeof(T)), rounded + __system_pagesize);
  } else
    __fib_unmap(p, sizeof(T));
}

// one radix entry can cover a whole aligned subtree outside the reservation
// WARNING: readers walk the directory without a lock so keep its pages mapped
struct __fib_radix {
  uintptr_t entry[256]{};
  __fib_radix *child[256]{};
};

inline __fib_radix __fib_outside_root{};
inline micron::atomic_flag __fib_radix_lock{};
inline constexpr unsigned __fib_top_shift = ((sizeof(uintptr_t) * 8 - __sheet_align_log2 - 1) / 8) * 8;

inline bool
__fib_index_range(__fib_radix &dir, unsigned shift, uintptr_t first, usize count, uintptr_t value) noexcept
{
  while ( count ) {
    const usize span = usize{ 1 } << shift;
    const usize part = micron::min(count, span - (first & (span - 1)));
    const auto index = (first >> shift) & 255;
    uintptr_t &entry = dir.entry[index];
    if ( part == span ) {
      micron::atom::store(&entry, value ? value : reinterpret_cast<uintptr_t>(dir.child[index]), micron::atomic_release);
    } else {
      auto *next = dir.child[index];
      if ( !next && value ) {
        next = static_cast<__fib_radix *>(__fib_map(sizeof(__fib_radix), micron::prot_read | micron::prot_write));
        if ( !next ) return false;
        dir.child[index] = next;
        micron::atom::store(&entry, reinterpret_cast<uintptr_t>(next), micron::atomic_release);
      }
      if ( next && !__fib_index_range(*next, shift - 8, first, part, value) ) return false;
    }
    first += part;
    count -= part;
  }
  return true;
}

inline bool
__fib_publish(__fib_region &range, bool active) noexcept
{
  const auto addr = reinterpret_cast<uintptr_t>(range.base);
  const auto count = range.reservation >> __sheet_align_log2;
  if ( !range.outside ) {
    usize first = (addr - reinterpret_cast<uintptr_t>(__va_base.get(micron::memory_order_relaxed))) >> __sheet_align_log2;
    for ( usize i = first; i < first + count; ++i )
      micron::atom::store(&__fib_regions[i], active ? &range : nullptr, micron::atomic_release);
    return true;
  }
  __fib_lock_guard guard{ &__fib_radix_lock };
  return __fib_index_range(__fib_outside_root, __fib_top_shift, addr >> __sheet_align_log2, count,
                           active ? reinterpret_cast<uintptr_t>(&range) | 1u : 0);
}

[[gnu::cold, gnu::noinline]] inline __fib_region *
__fib_lookup_outside(uintptr_t addr) noexcept
{
  __fib_radix *dir = &__fib_outside_root;
  const uintptr_t key = addr >> __sheet_align_log2;
  for ( int shift = __fib_top_shift; shift >= 0; shift -= 8 ) {
    const auto entry = micron::atom::load(&dir->entry[(key >> shift) & 255], micron::atomic_acquire);
    if ( !entry ) return nullptr;
    if ( entry & 1u ) return reinterpret_cast<__fib_region *>(entry - 1);
    dir = reinterpret_cast<__fib_radix *>(entry);
  }
  return nullptr;
}

[[gnu::always_inline]] inline __fib_region *
__fib_lookup(const void *p) noexcept
{
  const auto addr = reinterpret_cast<uintptr_t>(p);
  const auto base = reinterpret_cast<uintptr_t>(__va_base.get(micron::memory_order_relaxed));
  const uintptr_t off = addr - base;
  __fib_region *r;
  if ( base && off < __va_reservation_size ) [[likely]]
    r = micron::atom::load(&__fib_regions[off >> __sheet_align_log2], micron::atomic_acquire);
  else
    r = __fib_lookup_outside(addr);
  return r && addr - reinterpret_cast<uintptr_t>(r->base) < r->bytes ? r : nullptr;
}

inline bool
__fib_back(__fib_region &region, __arena *owner, usize bytes, bool direct) noexcept
{
  const auto padded = micron::math::arith::checked::add(bytes, __fib_guard + __sheet_align_mask);
  if ( padded.overflow ) [[unlikely]]
    return false;
  const usize len = padded.value & ~__sheet_align_mask;
  byte *base = nullptr;
  if ( len <= __va_reservation_size ) base = reinterpret_cast<byte *>(__va_carve_reserved(len));
  const bool outside = !base;
  if ( outside ) {
    if ( len > ~usize{} - __sheet_align ) return false;
    auto *raw = static_cast<byte *>(__fib_map(len + __sheet_align, __fib_reservation_prot));
    if ( !raw ) return false;
    const usize skip = (-reinterpret_cast<uintptr_t>(raw)) & __sheet_align_mask;
    base = raw + skip;
    if ( skip ) __fib_unmap(raw, skip);
    __fib_unmap(base + len, __sheet_align - skip);
  }
  if ( micron::mprotect(base, bytes, micron::prot_read | micron::prot_write) != 0 ) [[unlikely]] {
    if ( outside )
      __fib_unmap(base, len);
    else
      __va_release(micron::ptr_cast<addr_t *>(base), len);
    return false;
  }
  region = { owner, base, bytes, len, direct, false, outside };
  return true;
}

inline void
__fib_unback(__fib_region &r) noexcept
{
  if ( r.outside )
    __fib_unmap(r.base, r.reservation);
  else
    __va_release(micron::ptr_cast<addr_t *>(r.base), r.reservation);
}

}      // namespace abc
