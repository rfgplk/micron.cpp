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
#include "external.hpp"
#include "malloc_forward.hpp"
#include "tapi.hpp"
#include "../../../type_traits.hpp"
#include "../../../types.hpp"

#include "../../../except.hpp"

namespace abc
{

static inline bool
__is_sentinel(const byte *ptr) noexcept
{
  return ptr == reinterpret_cast<const byte *>(-1);
}

// test for a live allocation at this address
inline bool
is_present(addr_t *ptr)
{
  if ( external_is_present(reinterpret_cast<byte *>(ptr)) ) return true;
  // the calling thread need not own the block
  auto *owner = __query_arena(ptr);
  return owner && owner->present(ptr);
}

inline bool
is_present(byte *ptr)
{
  return is_present(micron::ptr_cast<addr_t *>(ptr));
}

template<typename T>
  requires(!micron::same_as<T, byte>)
bool
is_present(T *ptr)
{
  return is_present(reinterpret_cast<addr_t *>(ptr));
}

// within also accepts interior addresses
inline bool
within(const addr_t *ptr)
{
  if ( external_within(reinterpret_cast<const byte *>(ptr)) ) return true;
  auto *owner = __query_arena(ptr);
  return owner && owner->has_provenance(ptr);
}

inline bool
within(addr_t *ptr)
{
  return within(static_cast<const addr_t *>(ptr));
}

inline bool
within(byte *ptr)
{
  return within(micron::ptr_cast<addr_t *>(ptr));
}

inline void
relinquish(byte *ptr)      // WARNING: releases the entire window containing ptr
{
  if ( !ptr ) [[unlikely]]
    return;
  if ( auto *owner = __query_arena(ptr) ) owner->reset_page(ptr);
}

template<typename T>
  requires(!micron::same_as<T, byte>)
void
relinquish(T *__ptr)
{
  byte *ptr = reinterpret_cast<byte *>(__ptr);
  relinquish(ptr);
}

// track external mappings without granting storage from the arena

inline byte *
mark_at(byte *ptr, usize size)
{
  if ( !ptr or size == 0 ) [[unlikely]]
    return nullptr;

  auto *owner = __query_arena(ptr);
  if ( (owner && owner->has_provenance(micron::ptr_cast<addr_t *>(ptr))) || !register_external(ptr, size) ) [[unlikely]] {
    ABC_DOCTOR(if ( doctor::on_bad_free(ptr, size, "mark_at(): region already tracked by allocator", __FILE__, __LINE__) ) return nullptr;)
    micron::exc<micron::except::memory_error_abc_mark>("mark_at(): region already tracked by allocator");
    return nullptr;
  }

  return ptr;
}

inline byte *
unmark_at(byte *ptr, usize size)
{
  if ( !ptr or size == 0 ) [[unlikely]]
    return nullptr;

  if ( !external_is_present(ptr) ) [[unlikely]] {
    ABC_DOCTOR(if ( doctor::on_bad_free(ptr, size, "unmark_at(): region not tracked by allocator", __FILE__, __LINE__) ) return nullptr;)
    micron::exc<micron::except::memory_error_abc_unmark_untracked>("unmark_at(): region not tracked by allocator, cannot unmark");
    return nullptr;
  }

  if ( !unregister_external(ptr, size) ) [[unlikely]] {
    ABC_DOCTOR(if ( doctor::on_bad_free(ptr, size, "unmark_at(): failed to unmark region", __FILE__, __LINE__) ) return nullptr;)
    micron::exc<micron::except::memory_error_abc_unmark_failed>("unmark_at(): failed to unmark region");
    return nullptr;
  }

  return ptr;
}

inline micron::__chunk<byte>
balloc(usize size)
{
  if ( size == 0 ) [[unlikely]]
    return { nullptr, 0 };

  micron::__chunk<byte> mem = __worker_alloc(size);
  if ( __is_sentinel(mem.ptr) ) [[unlikely]]
    return { nullptr, 0 };
  ABC_DOCTOR(doctor::mark_chunk_alloc(mem.ptr);)      // the caller may write every byte of the grant
  return mem;
}

inline micron::__chunk<byte>
fetch(usize size)
{
  return balloc(size);
}

template<typename T>
  requires(micron::is_trivial_v<T>)
T *
fetch(void)
{
  auto mem = __worker_alloc(sizeof(T));
  if ( __is_sentinel(mem.ptr) ) [[unlikely]] {
    micron::exc<micron::except::memory_error_abc_fetch_oom>("fetch<T>(): allocation failed, out of memory");
    return nullptr;
  }
  return reinterpret_cast<T *>(mem.ptr);
}

// leave a tombstone
inline void
retire(byte *ptr)
{
  if ( !ptr ) [[unlikely]]
    return;

  if ( !__route_retire(ptr) ) [[unlikely]] {
    ABC_DOCTOR(if ( doctor::on_bad_free(ptr, 0, "retire(): tombstone free failed, pointer not allocated by this arena", __FILE__,
                                        __LINE__) ) return;)
    micron::exc<micron::except::memory_error_abc_retire>(
        "retire(): tombstone free failed, pointer may not have been allocated by this arena");
  }
}

template<typename T>
  requires(!micron::same_as<T, byte>)
void
retire(T *__ptr)
{
  byte *ptr = reinterpret_cast<byte *>(__ptr);
  retire(ptr);
}

inline __attribute__((malloc, alloc_size(1))) auto
alloc(usize size) -> byte *
{
  if ( size == 0 ) [[unlikely]]
    return nullptr;

  return __worker_alloc(size).ptr;
}

inline __attribute__((malloc, alloc_size(1))) byte *
salloc(usize size)
{
  if ( size == 0 ) [[unlikely]]
    return nullptr;

  micron::__chunk<byte> mem = __worker_alloc(size);
  if ( __is_sentinel(mem.ptr) ) [[unlikely]] {
    micron::exc<micron::except::memory_error_abc_salloc_oom>("salloc(): hardened allocation failed, out of memory");
    return nullptr;
  }

  if ( !mem.ptr ) return nullptr;
  micron::bzero(mem.ptr, __fib_doctor ? size : mem.len);

  return mem.ptr;
}

inline void
dealloc(byte *ptr)
{
  if ( !ptr ) [[unlikely]]
    return;

  // WARNING: teardown can hand us a pointer allocated by libc
  // ignore foreign pointers here since we have no way to recover their allocator
  if ( !__route_dealloc(ptr, 0) ) [[unlikely]] {
    ABC_DOCTOR(doctor::rejected_free(ptr, __FILE__, __LINE__); if constexpr ( __default_doctor_rescue ) return;)
    if constexpr ( __default_enforce_provenance ) static_cast<void>(fail_state());
  }
}

inline void
dealloc(byte *ptr, usize len)
{
  if ( !ptr ) [[unlikely]]
    return;
  if ( len == 0 ) [[unlikely]] {
    ABC_DOCTOR(if ( doctor::on_bad_free(ptr, 0, "dealloc(): zero-length free is invalid", __FILE__, __LINE__) ) return;)
    micron::exc<micron::except::memory_error_abc_dealloc_zero>("dealloc(): zero-length free is invalid");
    return;
  }

  ABC_DOCTOR(len = doctor::check_free_size(ptr, len, __FILE__, __LINE__);)
  // a sized free must match a grant from this allocator
  if ( !__route_dealloc(ptr, len) ) [[unlikely]] {
    ABC_DOCTOR(if ( doctor::on_bad_free(ptr, len, "dealloc(ptr,len): no arena owns this pointer", __FILE__, __LINE__) ) return;)
    micron::exc<micron::except::memory_error_abc_dealloc_size>(
        "dealloc(ptr,len): no arena owns this pointer (foreign provenance, double free, or interior pointer)");
  }
}

template<typename T>
  requires(!micron::same_as<T, byte>)
void
dealloc(T *__ptr)
{
  byte *ptr = reinterpret_cast<byte *>(__ptr);
  dealloc(ptr);
}

template<typename T>
  requires(!micron::same_as<T, byte>)
void
dealloc(T *__ptr, usize len)
{
  byte *ptr = reinterpret_cast<byte *>(__ptr);
  dealloc(ptr, len);
}

inline void
freeze_sheet(byte *ptr)
{
  if ( !ptr ) [[unlikely]]
    return;

  auto *owner = __query_arena(ptr);
  if ( !owner || !owner->freeze(ptr) ) [[unlikely]] {
    ABC_DOCTOR(if ( doctor::on_bad_free(ptr, 0, "freeze_sheet(): pointer not recognised by allocator", __FILE__, __LINE__) ) return;)
    micron::exc<micron::except::memory_error_abc_freeze>(
        "freeze_sheet(): failed to make allocator sheet read-only, pointer not recognised by allocator");
  }
}

template<typename T>
  requires(!micron::same_as<T, byte>)
void
freeze_sheet(T *__ptr)
{
  byte *ptr = reinterpret_cast<byte *>(__ptr);
  freeze_sheet(ptr);
}

inline void
freeze(byte *ptr)
{
  freeze_sheet(ptr);
}

template<typename T>
  requires(!micron::same_as<T, byte>)
void
freeze(T *__ptr)
{
  freeze_sheet(__ptr);
}

inline void
which(void)
{
  // mapped capacity and pages by compatibility tier
  usize tot_precise = 0, tot_small = 0, tot_medium = 0, tot_large = 0, tot_huge = 0;
  usize tot_all = 0, tot_meta_avail = 0;
  __for_each_live_arena([&](__arena &a) {
    tot_precise += a.total_usage_of_class<__class_precise>();
    tot_small += a.total_usage_of_class<__class_small>();
    tot_medium += a.total_usage_of_class<__class_medium>();
    tot_large += a.total_usage_of_class<__class_large>();
    tot_huge += a.total_usage_of_class<__class_huge>();
    tot_all += a.total_usage();
    tot_meta_avail += a.__available_buffer();
  });
  __debug_print("which(): precise tier allocated: ", tot_precise);
  __debug_print("which(): small tier allocated: ", tot_small);
  __debug_print("which(): medium tier allocated: ", tot_medium);
  __debug_print("which(): large tier allocated: ", tot_large);
  __debug_print("which(): huge tier allocated: ", tot_huge);
  __debug_print("which(): total: ", tot_all);
  __debug_print("which(): ordinary bytes available: ", tot_meta_avail);
}

inline micron::__chunk<byte>
launder_chunk(usize size)
{
  if ( size == 0 ) [[unlikely]]
    return { nullptr, 0 };

  auto *owner = __current_arena();
  if ( !owner ) return {};
  micron::__chunk<byte> mem = owner->launder(size);
  if ( __is_sentinel(mem.ptr) ) [[unlikely]] {
    micron::exc<micron::except::memory_error_abc_launder>("launder(): temporal allocation failed, out of memory");
    return { nullptr, 0 };
  }
  ABC_DOCTOR(doctor::mark_chunk_alloc(mem.ptr);)
  return mem;
}

inline byte *
launder(usize size)
{
  return launder_chunk(size).ptr;
}

inline constexpr usize native_block_alignment = __default_redzone ? 16 : __hdr_offset;

struct __aligned_prefix {
  byte *raw;
  uintptr_t guard;
};

// NOTE: the guard ties the prefix to its address and has no secret key
[[gnu::always_inline]] inline uintptr_t
__aligned_guard(const byte *aligned, const byte *raw) noexcept
{
  return reinterpret_cast<uintptr_t>(aligned) ^ reinterpret_cast<uintptr_t>(raw);
}

[[gnu::always_inline]] inline bool
__aligned_prefix_readable(const byte *ptr) noexcept
{
  auto *raw = __arena::__containing_block(__fib_lookup(ptr), const_cast<byte *>(ptr));
  return raw && usize(ptr - raw) >= sizeof(__aligned_prefix);
}

[[nodiscard, gnu::noinline, gnu::cold]] inline byte *
__aligned_verify(byte *raw) noexcept
{
  return is_present(raw) ? raw : nullptr;
}

[[nodiscard, gnu::always_inline]] inline byte *
__aligned_from_block(byte *ptr, byte *raw) noexcept
{
  if ( !raw || usize(ptr - raw) < sizeof(__aligned_prefix) ) return nullptr;
  __aligned_prefix prefix;
  micron::memcpy(reinterpret_cast<byte *>(&prefix), ptr - sizeof(prefix), sizeof(prefix));
  return prefix.raw == raw && prefix.guard == __aligned_guard(ptr, raw) ? raw : nullptr;
}

[[nodiscard, gnu::always_inline]] inline byte *
__aligned_base_of(byte *ptr) noexcept
{
  return __aligned_from_block(ptr, __arena::__containing_block(__fib_lookup(ptr), ptr));
}

template<bool Temporal>
[[nodiscard, gnu::always_inline]] inline micron::__chunk<byte>
__aligned_grant(usize alignment, usize size)
{
  if ( alignment == 0 || (alignment & (alignment - 1)) != 0 || size == 0 ) [[unlikely]]
    return {};
  const auto grant = [](usize bytes) {
    if constexpr ( Temporal )
      return launder_chunk(bytes);
    else
      return balloc(bytes);
  };
  if ( alignment <= native_block_alignment ) return grant(size);

  // whole grants start on a unit boundary
  // one alignment covers both the prefix and the padding
  const usize overhead = alignment >= __fib_unit ? alignment : alignment - 1 + sizeof(__aligned_prefix);
  usize total;
  if ( check_add_overflow(size, overhead, total) ) return {};
  micron::__chunk<byte> raw = grant(total);
  if ( !raw.ptr ) [[unlikely]]
    return {};
  const uintptr_t first = reinterpret_cast<uintptr_t>(raw.ptr) + sizeof(__aligned_prefix);
  const uintptr_t aligned = alignment == __fib_unit ? reinterpret_cast<uintptr_t>(raw.ptr) + __fib_unit
                                                    : (first + alignment - 1) & ~(static_cast<uintptr_t>(alignment) - 1);
  auto *prefix = reinterpret_cast<__aligned_prefix *>(aligned - sizeof(__aligned_prefix));
  prefix->raw = raw.ptr;
  prefix->guard = __aligned_guard(reinterpret_cast<const byte *>(aligned), raw.ptr);
  const usize displacement = static_cast<usize>(aligned - reinterpret_cast<uintptr_t>(raw.ptr));
  return { reinterpret_cast<byte *>(aligned), raw.len - displacement };
}

[[nodiscard]] inline micron::__chunk<byte>
aligned_balloc(usize alignment, usize size)
{
  return __aligned_grant<false>(alignment, size);
}

[[nodiscard]] inline micron::__chunk<byte>
aligned_launder(usize alignment, usize size)
{
  return __aligned_grant<true>(alignment, size);
}

inline void
aligned_dealloc(byte *ptr, usize alignment)
{
  if ( ptr == nullptr ) return;
  if ( alignment <= native_block_alignment ) {
    dealloc(ptr);
    return;
  }
  auto *prefix = micron::ptr_cast<__aligned_prefix *>(ptr - sizeof(__aligned_prefix));
  dealloc(prefix->raw);
}

inline void
aligned_dealloc(micron::__chunk<byte> memory, usize alignment)
{
  aligned_dealloc(memory.ptr, alignment);
}

inline void
aligned_retire(byte *ptr, usize alignment)
{
  if ( ptr == nullptr ) return;
  if ( alignment <= native_block_alignment ) {
    retire(ptr);
    return;
  }
  auto *prefix = micron::ptr_cast<__aligned_prefix *>(ptr - sizeof(__aligned_prefix));
  retire(prefix->raw);
}

inline void
aligned_retire(micron::__chunk<byte> memory, usize alignment)
{
  aligned_retire(memory.ptr, alignment);
}

template<bool MarkChunk>
[[nodiscard]] inline micron::__chunk<byte>
__resize_chunk(micron::__chunk<byte> old, usize size, usize preserve_bytes)
{
  if ( old.ptr == nullptr ) return balloc(size);
  if ( size == 0 ) {
    dealloc(old.ptr);
    return { nullptr, 0 };
  }
  __arena *const owner = __query_arena(old.ptr);
  if ( !owner ) return {};
  if constexpr ( __default_multithread_safe ) {
    if ( owner != __current_arena() ) {
      micron::__chunk<byte> next;
      if constexpr ( __fib_doctor && !MarkChunk )
        next = { alloc(size), size };
      else
        next = balloc(size);
      if ( next.ptr == nullptr ) return { nullptr, 0 };
      const usize retained = micron::min(preserve_bytes, old.len, next.len);
      if ( retained != 0 ) micron::memcpy(next.ptr, old.ptr, retained);
      dealloc(old.ptr, old.len);
      return next;
    }
  }
  byte *ptr = owner->resize(old.ptr, size, preserve_bytes);
  if ( ptr == nullptr ) return { nullptr, 0 };
  ABC_DOCTOR(if constexpr ( MarkChunk ) doctor::mark_chunk_alloc(ptr);)
  return { ptr, owner->__size_of_alloc(micron::ptr_cast<addr_t *>(ptr)) };
}

[[nodiscard]] inline micron::__chunk<byte>
resize_chunk(micron::__chunk<byte> old, usize size, usize preserve_bytes)
{
  // Only Doctor distinguishes a full chunk from a byte request. Otherwise share realloc's specialization.
  return __resize_chunk<__fib_doctor>(old, size, preserve_bytes);
}

[[nodiscard]] inline micron::__chunk<byte>
aligned_resize(micron::__chunk<byte> old, usize size, usize preserve_bytes, usize alignment)
{
  if ( old.ptr == nullptr ) return aligned_balloc(alignment, size);
  if ( size == 0 ) {
    aligned_dealloc(old, alignment);
    return { nullptr, 0 };
  }
  if ( alignment <= native_block_alignment ) return resize_chunk(old, size, preserve_bytes);

  micron::__chunk<byte> next = aligned_balloc(alignment, size);
  if ( next.ptr == nullptr ) return { nullptr, 0 };
  const usize copied = micron::min(old.len, next.len, preserve_bytes);
  if ( copied ) micron::memcpy(next.ptr, old.ptr, copied);
  aligned_dealloc(old, alignment);
  return next;
}

[[nodiscard]] inline micron::__chunk<byte>
balloc(usize size, usize alignment)
{
  return aligned_balloc(alignment, size);
}

[[nodiscard]] inline micron::__chunk<byte>
launder_chunk(usize size, usize alignment)
{
  return aligned_launder(alignment, size);
}

inline void
dealloc(micron::__chunk<byte> memory, usize alignment)
{
  aligned_dealloc(memory, alignment);
}

inline void
retire(micron::__chunk<byte> memory, usize alignment)
{
  aligned_retire(memory, alignment);
}

inline void
retire(byte *ptr, usize alignment)
{
  aligned_retire(ptr, alignment);
}

template<typename T>
usize
query_size(T *ptr)
{
  if ( !ptr ) [[unlikely]]
    return 0;

  const usize external = external_query_size(reinterpret_cast<const byte *>(ptr));
  if ( external ) return external;
  __arena *const owner = __query_arena(ptr);
  if ( !owner ) return 0;
  if constexpr ( __default_multithread_safe ) {
    if ( owner != __current_arena() ) return owner->__shared_size_of_alloc(micron::ptr_cast<addr_t *>(ptr));
  }
  return owner->__size_of_alloc(micron::ptr_cast<addr_t *>(ptr));
}

inline usize
musage(void)
{
  usize total = 0;
  __for_each_live_arena([&](__arena &a) { total += a.total_usage(); });
  return total;
}

template<u64 Sz>
usize
musage(void)
{
  usize total = 0;
  __for_each_live_arena([&](__arena &a) { total += a.template total_usage_of_class<Sz>(); });
  return total;
}

inline __attribute__((malloc, alloc_size(1))) void *
malloc(usize size)
{
  return reinterpret_cast<void *>(abc::alloc(size));
}

inline void *
calloc(usize num, usize size)
{
  if ( num == 0 or size == 0 ) return nullptr;

  usize total;
  if ( check_mul_overflow(num, size, total) ) [[unlikely]]
    return nullptr;

  byte *mem = abc::alloc(total);
  if ( !mem ) return nullptr;
  micron::zero(mem, total);
  return mem;
}

inline void *
realloc(void *ptr, usize size)
{
  if ( !ptr ) return reinterpret_cast<void *>(abc::alloc(size));

  if ( size == 0 ) {
    abc::free(ptr);
    return nullptr;
  }

  byte *const old = reinterpret_cast<byte *>(ptr);

  // a pointer from posix_memalign can sit inside the grant
  // realloc only preserves the contents
  if ( byte *const raw = __aligned_base_of(old) ) [[unlikely]] {
    const usize block = query_size(raw);
    const usize displacement = static_cast<usize>(old - raw);
    const usize usable = block > displacement ? block - displacement : 0;
    byte *const next = abc::alloc(size);
    if ( next == nullptr ) [[unlikely]]
      return nullptr;
    const usize kept = usable < size ? usable : size;
    if ( kept != 0 ) micron::memcpy(next, old, kept);
    abc::dealloc(raw);
    return reinterpret_cast<void *>(next);
  }

  const usize old_size = query_size(old);
  micron::__chunk<byte> result = __resize_chunk<false>({ old, old_size }, size, old_size);
  if ( !result.ptr ) [[unlikely]] {
    if ( old_size ) return nullptr;      // keep the old grant live on failure
    ABC_DOCTOR(if ( doctor::on_bad_free(reinterpret_cast<byte *>(ptr), size, "realloc(): pointer not recognised or allocation OOM",
                                        __FILE__, __LINE__) ) return nullptr;)
    micron::exc<micron::except::memory_error_abc_realloc_unknown>("realloc(): resize failed (pointer not recognised or allocation OOM)");
    return nullptr;
  }
  return reinterpret_cast<void *>(result.ptr);
}

inline void
free(void *ptr)
{
  if ( !ptr ) [[unlikely]]
    return;
  byte *const p = reinterpret_cast<byte *>(ptr);
  if constexpr ( __default_enforce_provenance || __fib_doctor ) {
    auto *raw = __aligned_base_of(p);
    dealloc(raw ? raw : p);
    return;
  }
  auto *me = __free_arena();
  if ( !me ) [[unlikely]] {
    auto *raw = __aligned_base_of(p);
    __route_dealloc_slow(nullptr, raw ? raw : p, 0);
    return;
  }
  __fib_gate::owner access{ me->__gate };
  if ( me->__hot_pop(p) || me->__hint_pop(p) ) return;
  if ( auto *raw = __aligned_from_block(p, me->__hot_base_of(p)) )
    if ( me->__hot_pop(raw) ) return;
  auto *region = __fib_lookup(p);
  if ( !region ) return;
  auto *base = __arena::__containing_block(region, p);
  if ( base != p ) base = __aligned_from_block(p, base);
  if ( region->owner != me ) {
    abc::dealloc(base ? base : p);
    return;
  }
  if ( !base ) return;
  if ( base != p && (me->__hot_pop(base) || me->__hint_pop(base)) ) return;
  me->__pop_known(base, 0, region);
}

// the aligned address can differ from the block start

inline void *
aligned_alloc(usize alignment, usize size)
{
  if ( alignment == 0 or (alignment & (alignment - 1)) != 0 ) [[unlikely]]
    return nullptr;

  if ( size % alignment != 0 ) [[unlikely]]
    return nullptr;

  if ( size == 0 ) [[unlikely]]
    return nullptr;

  return reinterpret_cast<void *>(aligned_balloc(alignment, size).ptr);
}

inline void
aligned_free(void *ptr)
{
  if ( !ptr ) [[unlikely]]
    return;

  byte *aligned = reinterpret_cast<byte *>(ptr);
  if ( is_present(aligned) ) {
    abc::dealloc(aligned);
    return;
  }

  if ( byte *const raw = __aligned_base_of(aligned) ) {
    abc::dealloc(raw);
    return;
  }

  ABC_DOCTOR(
      if ( doctor::on_bad_free(aligned, 0, "aligned_free(): not an aligned_alloc pointer (no valid prefix)", __FILE__, __LINE__) ) return;)
  micron::exc<micron::except::memory_error_abc_aligned_free_bad>(
      "aligned_free(): stashed raw pointer is invalid, this pointer was not allocated by aligned_alloc");
}

inline void
aligned_free(void *ptr, usize alignment)
{
  aligned_dealloc(reinterpret_cast<byte *>(ptr), alignment);
}

};      // namespace abc

// out of process inspection
#include "inspect.hpp"

#include "doctor.hpp"

#include "malloc-c.hpp"
