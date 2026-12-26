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

#if !defined(MICRON_ABC_SINGLE_THREADED) && !defined(MICRON_ABC_MT)
#define MICRON_ABC_MT 1
#endif

#include "../../../bits/__profile.hpp"
#include "../../../memory/allocation/kmemory.hpp"

namespace abc
{

constexpr static const bool __is_constrained = false;
constexpr static const usize __system_pagesize = micron::page_size;

// WARNING: persistent allocations keep their addresses even after free
#if defined(MICRON_ABC_PERSISTENT)
constexpr static const bool __default_persistent_mode = true;
#else
constexpr static const bool __default_persistent_mode = false;
#endif

constexpr static const usize __class_arena_internal = 1024;
constexpr static const usize __class_precise_shift = 8;
constexpr static const usize __class_small_shift = 9;
constexpr static const usize __class_medium_shift = 12;
constexpr static const usize __class_large_shift = 15;
constexpr static const usize __class_huge_shift = 18;
constexpr static const usize __class_1mb_shift = 20;
constexpr static const usize __class_gb_shift = 29;
constexpr static const usize __class_precise = (1 << __class_precise_shift);
constexpr static const usize __class_small = (1 << __class_small_shift);
constexpr static const usize __class_medium = (1 << __class_medium_shift);
constexpr static const usize __class_large = (1 << __class_large_shift);
constexpr static const usize __class_huge = (1 << __class_huge_shift);
constexpr static const usize __class_1mb = (1 << __class_1mb_shift);
constexpr static const usize __class_gb = (1 << __class_gb_shift);
constexpr static const usize __alloc_limit = 0;      // checked only in constrained mode

// legacy sheet sizes
// NOTE: the reservation rounds mappings up to a whole granule
#ifndef MICRON_ABC_CACHE_SIZE_FACTOR
#define MICRON_ABC_CACHE_SIZE_FACTOR (1 << 13)
#endif
#ifndef MICRON_ABC_ARENA_PAGE_BUF
#define MICRON_ABC_ARENA_PAGE_BUF 512
#endif
constexpr static const usize __default_cache_size_factor = MICRON_ABC_CACHE_SIZE_FACTOR;      // in units of the precise class size
constexpr static const usize __default_arena_page_buf = MICRON_ABC_ARENA_PAGE_BUF;            // metadata pages
constexpr static const usize __default_magic_size = micron::numeric_limits<usize>::max();
constexpr static const usize __default_minimum_page_mul = 16;      // minimum sheet size in pages

#ifndef MICRON_ABC_PREALLOC_FACTOR
#define MICRON_ABC_PREALLOC_FACTOR 0.0075f
#endif
constexpr static const f32 __default_prealloc_factor = MICRON_ABC_PREALLOC_FACTOR;
constexpr static const usize __default_cache_step = 768;

constexpr static const bool __default_launder
    = false;      // allow repeated grants at the same address
constexpr static const bool __default_lazy_construct = true;
constexpr static const bool __default_single_instance = true;
constexpr static const bool __default_global_instance = false;
#if defined(MICRON_ABC_SINGLE_THREADED)
constexpr static const bool __default_multithread_safe = false;
#define __micron_abc_mt_resolved 1
#else
constexpr static const bool __default_multithread_safe = true;
#endif
#ifndef MICRON_ABC_EAGER_HOT_TIERS
#define MICRON_ABC_EAGER_HOT_TIERS true
#endif
constexpr static const bool __default_eager_hot_tiers = MICRON_ABC_EAGER_HOT_TIERS;

// a cached slot would let another allocation reuse a persistent address
constexpr static const bool __default_per_class_free_cache = __default_persistent_mode ? false : true;

// zero checks the tombstone ratio on every free
// otherwise count frees between sweeps
constexpr static const u32 __default_tombstone_sweep_interval = 64;

// each sheet needs a range entry and a bit in the space mask
// leave more room for the three smaller tiers
#ifndef MICRON_ABC_MAX_SHEETS_PRECISE
#define MICRON_ABC_MAX_SHEETS_PRECISE 512
#endif
#ifndef MICRON_ABC_MAX_SHEETS_SMALL
#define MICRON_ABC_MAX_SHEETS_SMALL 512
#endif
#ifndef MICRON_ABC_MAX_SHEETS_MEDIUM
#define MICRON_ABC_MAX_SHEETS_MEDIUM 512
#endif
#ifndef MICRON_ABC_MAX_SHEETS_LARGE
#define MICRON_ABC_MAX_SHEETS_LARGE 128
#endif
#ifndef MICRON_ABC_MAX_SHEETS_HUGE
#define MICRON_ABC_MAX_SHEETS_HUGE 128
#endif
constexpr static const u32 __max_sheets_precise = MICRON_ABC_MAX_SHEETS_PRECISE;
constexpr static const u32 __max_sheets_small = MICRON_ABC_MAX_SHEETS_SMALL;
constexpr static const u32 __max_sheets_medium = MICRON_ABC_MAX_SHEETS_MEDIUM;
constexpr static const u32 __max_sheets_large = MICRON_ABC_MAX_SHEETS_LARGE;
constexpr static const u32 __max_sheets_huge = MICRON_ABC_MAX_SHEETS_HUGE;
constexpr static const u32 __max_sheets_arena_internal = 64;

// maximum cached grants per tier
// zero disables the cache for that tier
#ifndef MICRON_ABC_CACHE_SLOTS_PRECISE
#define MICRON_ABC_CACHE_SLOTS_PRECISE 32
#endif
#ifndef MICRON_ABC_CACHE_SLOTS_SMALL
#define MICRON_ABC_CACHE_SLOTS_SMALL 16
#endif
#ifndef MICRON_ABC_CACHE_SLOTS_MEDIUM
#define MICRON_ABC_CACHE_SLOTS_MEDIUM 8
#endif
#ifndef MICRON_ABC_CACHE_SLOTS_LARGE
#define MICRON_ABC_CACHE_SLOTS_LARGE 4
#endif
constexpr static const u32 __cache_slots_precise = MICRON_ABC_CACHE_SLOTS_PRECISE;
constexpr static const u32 __cache_slots_small = MICRON_ABC_CACHE_SLOTS_SMALL;
constexpr static const u32 __cache_slots_medium = MICRON_ABC_CACHE_SLOTS_MEDIUM;
constexpr static const u32 __cache_slots_large = MICRON_ABC_CACHE_SLOTS_LARGE;
constexpr static const u32 __cache_slots_huge = 0;

static_assert(__default_single_instance != __default_global_instance,
              "abcmalloc constexpr: __default_single_instance cannot be set simultaneously with __default_global_instance.");

constexpr static const byte __default_fail_result = 0;      // 0 abort  1 report and abort  2 report and return
constexpr static const usize __default_max_retries = 2;

#define __MICRON_ABCMALLOC_CRITICAL_EXIT 11
constexpr static const bool __default_saturated_mode = true;
constexpr static const usize __default_overcommit
    = 1;      // page request multiplier

constexpr static const bool __default_init_large_pages = false;
constexpr static const bool __default_oom_enable = false;      // samples system memory periodically
constexpr static const bool __default_borrow_auto = true;
constexpr static const float __default_oom_limit_warn = 0.1f;
constexpr static const float __default_oom_limit_error = 0.2f;
constexpr static const u32 __default_oom_check_interval = 1024;

// check that the address belongs to the allocator
#ifndef MICRON_ABC_ENFORCE_PROVENANCE
#define MICRON_ABC_ENFORCE_PROVENANCE false
#endif
constexpr static const bool __default_enforce_provenance = MICRON_ABC_ENFORCE_PROVENANCE;
// tombstones prevent reuse until the mapping goes away
constexpr static const bool __tombstone_precise = false;
constexpr static const bool __tombstone_small = false;
constexpr static const bool __tombstone_medium = false;
constexpr static const bool __tombstone_large = true;
constexpr static const bool __tombstone_huge = true;
constexpr static const bool __default_tombstone
    = __tombstone_precise || __tombstone_small || __tombstone_medium || __tombstone_large || __tombstone_huge;
#ifndef MICRON_ABC_GUARD_PAGES
#define MICRON_ABC_GUARD_PAGES true
#endif
constexpr static const bool __default_insert_guard_pages = MICRON_ABC_GUARD_PAGES;
constexpr static const int __default_guard_page_perms = micron::prot_none;

constexpr static const bool __default_self_cleanup = false;

static_assert(!(__default_persistent_mode && __default_launder),
              "abcmalloc: persistent mode is incompatible with __default_launder (it reuses addresses).");
static_assert(!(__default_persistent_mode && __default_self_cleanup),
              "abcmalloc: persistent mode requires __default_self_cleanup off (arena dtor must not unmap).");
static_assert(!(__default_persistent_mode && __default_per_class_free_cache),
              "abcmalloc: persistent mode requires __default_per_class_free_cache off (it regrants freed blocks).");
constexpr static const bool __default_debug_notices = false;
#ifndef MICRON_ABC_ZERO_ON_ALLOC
#define MICRON_ABC_ZERO_ON_ALLOC false
#endif
constexpr static const bool __default_zero_on_alloc = MICRON_ABC_ZERO_ON_ALLOC;
#ifndef MICRON_ABC_ZERO_ON_FREE
#define MICRON_ABC_ZERO_ON_FREE false
#endif
constexpr static const bool __default_zero_on_free = MICRON_ABC_ZERO_ON_FREE;
constexpr static const bool __default_full_on_free = false;
constexpr static const bool __default_sanitize = false;
constexpr static const byte __default_sanitize_with_on_alloc = 0xcc;

#if defined(MICRON_ABC_STATS)
constexpr static const bool __default_collect_stats = true;
#else
constexpr static const bool __default_collect_stats = false;
#endif
constexpr static const byte __default_double_free_action = 2;
// 0 ignore  1 report  2 abort

#ifndef MICRON_ABC_GUARD_ARENA_METADATA
#if defined(ABCMALLOC_DOCTOR_HELP)
#define MICRON_ABC_GUARD_ARENA_METADATA true
#else
#define MICRON_ABC_GUARD_ARENA_METADATA false
#endif
#endif
constexpr static const bool __default_guard_arena_metadata = MICRON_ABC_GUARD_ARENA_METADATA;
// protect the end of the metadata mapping

constexpr static const bool __default_check_alignment = false;

#ifndef MICRON_ABC_POISON_ON_FREE
#define MICRON_ABC_POISON_ON_FREE false
#endif
constexpr static const bool __default_poison_on_free = MICRON_ABC_POISON_ON_FREE;
// fill released bytes to expose stale reads

constexpr static const byte __default_poison_byte = 0x7B;

#ifndef MICRON_ABC_REDZONE
#define MICRON_ABC_REDZONE false
#endif
constexpr static const bool __default_redzone
    = MICRON_ABC_REDZONE;      // reserve one canary on each side of the grant

constexpr static const byte __default_redzone_byte = 0xC1;
// keep a multiple of __rz_min_align
constexpr static const usize __default_redzone_size = 16;

// doctor options
#if defined(ABCMALLOC_DOCTOR_HELP)
constexpr static const bool __default_doctor_help = true;
#if defined(ABCMALLOC_DOCTOR_RESCUE)
constexpr static const bool __default_doctor_rescue = true;
#else
constexpr static const bool __default_doctor_rescue = false;
#endif
#if defined(ABCMALLOC_DOCTOR_RESCUE_CONSERVATIVE)
constexpr static const bool __default_doctor_rescue_conservative
    = true;      // conservative rescue skips in place repairs
#else
constexpr static const bool __default_doctor_rescue_conservative = false;
#endif
constexpr static const bool __default_doctor_harden = true;      // enable the extra allocation checks
constexpr static const bool __default_doctor_leak_report_at_exit = true;      // dump live grants at exit
constexpr static const int __default_doctor_color = 2;      // 0 plain  1 color  2 check stderr for a terminal
constexpr static const bool __default_doctor_crash_safe
    = true;      // guard reads of damaged or unmapped memory
constexpr static const bool __default_doctor_canary = true;                    // save the header and fill unused bytes with a canary
constexpr static const byte __default_doctor_canary_byte = 0x5A;
constexpr static const bool __default_doctor_backtrace = true;                 // walk frame pointers at allocation time
constexpr static const usize __default_doctor_max_records = (1ull << 24);      // drop nonlive records above the soft limit
static_assert(!__default_doctor_rescue || __default_doctor_help, "abcmalloc: doctor rescue requires __default_doctor_help");
static_assert(!__default_doctor_harden || __default_doctor_help, "abcmalloc: doctor harden requires __default_doctor_help");
static_assert(!__default_doctor_rescue_conservative || __default_doctor_rescue,
              "abcmalloc: doctor rescue_conservative requires __default_doctor_rescue");
#endif
};      // namespace abc
