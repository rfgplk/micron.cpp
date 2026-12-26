// Distributed under the MIT License.
// See LICENSE for details.
#pragma once

// included after the target profile
#include "../../../bits/__profile.hpp"

namespace abc
{

// virtual address space
#if defined(__micron_arch_width_64)
inline constexpr usize __sheet_align_log2 = 21;      // 2 mib
#else
inline constexpr usize __sheet_align_log2 = 16;      // 64 kib
#endif
inline constexpr usize __sheet_align = 1ULL << __sheet_align_log2;
inline constexpr usize __sheet_align_mask = __sheet_align - 1;

#ifndef MICRON_ABC_VA_RESERVE_SIZE
#if defined(__micron_arch_width_64)
// 256 gib
#define MICRON_ABC_VA_RESERVE_SIZE (256ULL << 30)
#else
// reserve 1 gib for the coroutine engine
#define MICRON_ABC_VA_RESERVE_SIZE (1024U << 20)
#endif
#endif
inline constexpr usize __va_reservation_size = MICRON_ABC_VA_RESERVE_SIZE;
static_assert(__va_reservation_size >= __sheet_align, "abcmalloc: MICRON_ABC_VA_RESERVE_SIZE must be at least one sheet granule.");
static_assert((__va_reservation_size & __sheet_align_mask) == 0,
              "abcmalloc: MICRON_ABC_VA_RESERVE_SIZE must be a whole multiple of the sheet granule.");

inline constexpr usize __va_free_granules = __va_reservation_size >> __sheet_align_log2;
inline constexpr usize __va_free_cap = sizeof(usize) == 4 && __va_free_granules > 1024 ? 1024 : __va_free_granules;

#ifndef FIBMALLOC_GUARD_PAGES
#define FIBMALLOC_GUARD_PAGES __default_insert_guard_pages
#endif
inline constexpr usize __fib_guard = FIBMALLOC_GUARD_PAGES ? __system_pagesize : 0;

// worker provisioning and reuse
#ifndef FIBMALLOC_WORKERS
#define FIBMALLOC_WORKERS 64
#endif
#ifndef FIBMALLOC_BYTES_PER_WORKER
#define FIBMALLOC_BYTES_PER_WORKER 0
#endif
#ifndef FIBMALLOC_RETAIN_BYTES_PER_WORKER
#if defined(__micron_arch_amd64)
#define FIBMALLOC_RETAIN_BYTES_PER_WORKER (24u << 20)
#else
#define FIBMALLOC_RETAIN_BYTES_PER_WORKER 0
#endif
#endif
#ifndef FIBMALLOC_BITMAP_REUSE
#define FIBMALLOC_BITMAP_REUSE 1
#endif
#ifndef FIBMALLOC_RUN_BATCH
#define FIBMALLOC_RUN_BATCH 0
#endif
#ifndef FIBMALLOC_SUBTREE_RECLAIM
#define FIBMALLOC_SUBTREE_RECLAIM 0
#endif
#ifndef FIBMALLOC_RUN_HINT_COUNT
#define FIBMALLOC_RUN_HINT_COUNT 256u
#endif
// NOTE: keep the full record for sized scrubbing, diagnostics and the inspection descriptor
#if defined(ABCMALLOC_DOCTOR_HELP) || defined(MICRON_ABC_INSPECT_DETAILS)
inline constexpr bool __fib_pointer_inbox = false;
#else
inline constexpr bool __fib_pointer_inbox = sizeof(usize) == sizeof(u64) && __default_multithread_safe && !__default_zero_on_free
                                            && !__default_poison_on_free && !__default_full_on_free;
#endif
#ifndef FIBMALLOC_INBOX_SIZE
#define FIBMALLOC_INBOX_SIZE (::abc::__fib_pointer_inbox ? 512u : 64u)
#endif
static_assert(FIBMALLOC_INBOX_SIZE >= 2 && !(FIBMALLOC_INBOX_SIZE & (FIBMALLOC_INBOX_SIZE - 1)),
              "FIBMALLOC_INBOX_SIZE must be a power of two of at least two entries");
static_assert(FIBMALLOC_RETAIN_BYTES_PER_WORKER >= 0 && FIBMALLOC_RETAIN_BYTES_PER_WORKER <= ~usize{});
static_assert(FIBMALLOC_BITMAP_REUSE == 0 || FIBMALLOC_BITMAP_REUSE == 1);
static_assert(FIBMALLOC_RUN_BATCH == 0 || FIBMALLOC_RUN_BATCH == 1);
static_assert(FIBMALLOC_SUBTREE_RECLAIM == 0 || FIBMALLOC_SUBTREE_RECLAIM == 1);
static_assert(FIBMALLOC_RUN_HINT_COUNT > 0 && FIBMALLOC_RUN_HINT_COUNT <= ~0u
              && !(FIBMALLOC_RUN_HINT_COUNT & (FIBMALLOC_RUN_HINT_COUNT - 1)));
#ifndef FIBMALLOC_CLASS_DEMAND
#define FIBMALLOC_CLASS_DEMAND                                                                                                             \
  {                                                                                                                                        \
  }
#endif
#ifndef MICRON_ABC_MAX_ARENAS
#define MICRON_ABC_MAX_ARENAS FIBMALLOC_WORKERS
#endif
inline constexpr u32 __max_arenas = MICRON_ABC_MAX_ARENAS;
static_assert(__max_arenas >= 1, "abcmalloc: MICRON_ABC_MAX_ARENAS must be at least 1.");

#if ABC_FIB_CACHE_LIMITS
// precise and small tiers use magazines, medium and large use parked runs
inline constexpr u32 __fib_cache_limits[]{ __cache_slots_precise, __cache_slots_small, __cache_slots_medium, __cache_slots_large, 0 };
static_assert(__cache_slots_medium <= 65535 && __cache_slots_large <= 65535);
#endif
#if ABC_FIB_SHEET_LIMITS
inline constexpr u32 __fib_sheet_limits[]{ __max_sheets_precise, __max_sheets_small, __max_sheets_medium, __max_sheets_large,
                                           __max_sheets_huge };
#endif

inline constexpr usize __fib_bytes_per_worker = FIBMALLOC_BYTES_PER_WORKER;
inline constexpr usize __fib_retain_bytes = FIBMALLOC_RETAIN_BYTES_PER_WORKER;
inline constexpr unsigned __fib_hint_count = FIBMALLOC_RUN_HINT_COUNT;
inline constexpr usize __fib_inbox_size = FIBMALLOC_INBOX_SIZE;
inline constexpr bool __fib_bitmap_reuse = FIBMALLOC_BITMAP_REUSE;
inline constexpr bool __fib_run_batch = FIBMALLOC_RUN_BATCH;
inline constexpr bool __fib_subtree_reclaim = FIBMALLOC_SUBTREE_RECLAIM;
inline constexpr usize __fib_classes = 129;
inline constexpr usize __fib_class_demand[__fib_classes] = FIBMALLOC_CLASS_DEMAND;

inline constexpr bool __fib_has_class_demand = [] {
  for ( auto count : __fib_class_demand )
    if ( count ) return true;
  return false;
}();
inline constexpr bool __fib_provisioned = __fib_bytes_per_worker || __fib_has_class_demand;

#if defined(__micron_freestanding)
inline u32 __oom_budget{};
#else
inline thread_local u32 __oom_budget{};
#endif

#if defined(MICRON_ABC_INSPECT_HISTORY)
#define ABC_HISTORY(...) __VA_ARGS__
#else
#define ABC_HISTORY(...)
#endif

#if defined(ABCMALLOC_DOCTOR_HELP)
inline constexpr bool __fib_doctor = true;
#else
inline constexpr bool __fib_doctor = false;
#endif

#if defined(__micron_sanitizer_owns_heap)
inline constexpr bool __fib_sanitizer_heap = true;
#else
inline constexpr bool __fib_sanitizer_heap = false;
#endif

// NOTE: the simd header checks for sse2 or neon before constexpr branches are discarded
#if !defined(__micron_simd_generic) && !defined(MICRON_NO_SIMD) && (defined(__micron_x86_sse2) || defined(__micron_arm_neon))
#define ABC_FIB_SIMD 1
#else
#define ABC_FIB_SIMD 0
#endif

}      // namespace abc
