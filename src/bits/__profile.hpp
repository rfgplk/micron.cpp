//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// NOTE: should stay pure preprocessor and include nothing, avoid ordering spaghetti
//
// WARNING: every header that reads one of these knobs ___MUST___ include this file directly

#if defined(__micron_arch_riscv64) && !defined(MICRON_ABC_VA_RESERVE_SIZE)
// NOTE: leave room for the rest of the process on sv39
#define MICRON_ABC_VA_RESERVE_SIZE (256ULL << 20)
#endif

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// MICRON_PROFILE_TINY
#if defined(MICRON_PROFILE_TINY)

#ifndef MICRON_ABC_EAGER_HOT_TIERS
#define MICRON_ABC_EAGER_HOT_TIERS false      // the big one: no prealloc_share mappings, no sysinfo
#endif
#ifndef MICRON_ABC_ARENA_PAGE_BUF
#define MICRON_ABC_ARENA_PAGE_BUF 64      // 256 KiB requested, floors at the 2 MiB granule
#endif
#ifndef MICRON_ABC_CACHE_SIZE_FACTOR
#define MICRON_ABC_CACHE_SIZE_FACTOR 512      // 128 KiB requested, floors at the 2 MiB granule
#endif
#ifndef MICRON_ABC_VA_RESERVE_SIZE
#define MICRON_ABC_VA_RESERVE_SIZE (sizeof(void *) == 8 ? (4ULL << 30) : (1024U << 20))
#endif
#ifndef MICRON_ABC_MAX_ARENAS
#define MICRON_ABC_MAX_ARENAS 4      // ~210 KiB of pool storage, overflow list covers the rest
#endif
#ifndef MICRON_ATEXIT_CAP
#define MICRON_ATEXIT_CAP 64      // 64 KiB -> 1 KiB
#endif
#ifndef MICRON_MEM_NO_PROBE
#define MICRON_MEM_NO_PROBE 1      // drops the serializing cpuid burst in __micron_mem_init
#endif

#endif      // MICRON_PROFILE_TINY
