//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../types.hpp"

namespace micron
{

// included
inline const addr_t *map_failed = reinterpret_cast<addr_t *>(~static_cast<uintptr_t>(0));
constexpr static const i32 prot_read = 0x1;             /* page can be read.  */
constexpr static const i32 prot_write = 0x2;            /* page can be written.  */
constexpr static const i32 prot_exec = 0x4;             /* page can be executed.  */
constexpr static const i32 prot_none = 0x0;             /* page can not be accessed.  */
// declare the maximum permissions for reservations committed with mprotect
inline constexpr i32 prot_reserve = (prot_read | prot_write) << 3;
inline constexpr i32 map_shared = 1;
inline constexpr i32 map_private = 2;
inline constexpr i32 map_fixed = 0x10;
inline constexpr i32 map_file = 0;
inline constexpr i32 map_stack = 0x2000;
inline constexpr i32 map_nosync = 0x8000;
inline constexpr i32 map_anonymous = 0x1000;
inline constexpr i32 map_anon = map_anonymous;
inline constexpr i32 map_guard = 0x10000;
inline constexpr i32 map_excl = 0x4000;
inline constexpr i32 map_fixed_noreplace = map_fixed | map_excl;
inline constexpr i32 map_nocore = 0x20000;
inline constexpr i32 map_populate = 0x40000;
inline constexpr i32 map_huge_shift = 24;
inline constexpr i32 map_huge_mask = 0xff;
inline constexpr i32 map_aligned_super = 21 << map_huge_shift;
inline constexpr i32 map_huge_2mb = 21 << map_huge_shift;

/* flags to `msync'.  */
constexpr static const i32 ms_async = 1;      /* sync memory asynchronously.  */
constexpr static const i32 ms_sync = 4;       /* synchronous memory sync.  */
constexpr static const i32 ms_invalidate = 2; /* invalidate the caches.  */

constexpr static const i32 madv_normal = 0;       /* no further special treatment.  */
constexpr static const i32 madv_random = 1;       /* expect random page references.  */
constexpr static const i32 madv_sequential = 2;   /* expect sequential page references.  */
constexpr static const i32 madv_willneed = 3;     /* will need these pages.  */
constexpr static const i32 madv_dontneed = 4;     /* don't need these pages.  */
inline constexpr i32 madv_free = 6;
inline constexpr i32 madv_nosync = 11;
inline constexpr i32 madv_autosync = 7;
inline constexpr i32 madv_dontdump = 8;
inline constexpr i32 madv_dodump = 9;
inline constexpr i32 madv_protect = 10;

constexpr static const i32 posix_madv_normal = 0;     /* no further special treatment.  */
constexpr static const i32 posix_madv_random = 1;     /* expect random page references.  */
constexpr static const i32 posix_madv_sequential = 2; /* expect sequential page references.  */
constexpr static const i32 posix_madv_willneed = 3;   /* will need these pages.  */
constexpr static const i32 posix_madv_dontneed = 4;   /* don't need these pages.  */

constexpr static const i32 mcl_current = 1; /* lock all currently mapped pages.  */
constexpr static const i32 mcl_future = 2;  /* lock all additions to address
                          space.  */

inline constexpr unsigned shm_allow_sealing = 1;
inline constexpr unsigned shm_grow_on_write = 2;
inline constexpr unsigned shm_largepage = 4;
inline constexpr unsigned mfd_huge_shift = 26;
inline constexpr unsigned mfd_huge_mask = 0xfc000000u;

constexpr static const i32 mfd_cloexec = 0x0001;       /* set FD_CLOEXEC on the new FD */
constexpr static const i32 mfd_allow_sealing = 0x0002; /* allow sealing operations */
constexpr static const i32 mfd_hugetlb = 0x0004;       /* large-page shared memory */
constexpr static const i32 mfd_huge_2mb = (21 << mfd_huge_shift);
constexpr static const i32 mfd_huge_1gb = (30 << mfd_huge_shift);
constexpr static const i32 seal_shrink = 0x0002;
constexpr static const i32 seal_grow = 0x0004;
constexpr static const i32 seal_write = 0x0008;
constexpr static const i32 add_seals = 16;

/* helper for unknown/unused bits */
constexpr static const unsigned mfd_unused_mask = ~(mfd_cloexec | mfd_allow_sealing | mfd_hugetlb | mfd_huge_mask);

enum class mem_prots : i32 { read = 1, write = 2, exec = 4, none = 0, __end };
enum class map_types : i32 { shared = 1, mmap_private = 2, fixed = map_fixed, file = 0, anonymous = map_anon, anon = map_anon, __end };
}      // namespace micron
