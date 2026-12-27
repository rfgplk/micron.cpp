//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../syscall.hpp"
#include "../../types.hpp"
#include "types.hpp"

namespace micron
{
namespace posix
{

struct statfs_t {
  unsigned long f_flags, f_bsize, f_frsize, f_iosize;
  u64 f_blocks, f_bfree, f_bavail, f_bresvd;
  u64 f_files, f_ffree, f_favail, f_fresvd;
  u64 f_syncreads, f_syncwrites, f_asyncreads, f_asyncwrites;
  i32 f_fsidx[2];
  unsigned long f_fsid, f_namemax;
  u32 f_owner;
  u64 f_spare[4];
  char f_fstypename[32], f_mntonname[1024], f_mntfromname[1024], f_mntfromlabel[1024];
};
static_assert(sizeof(statfs_t) == (sizeof(long) == 4 ? 3268 : 3296) && __builtin_offsetof(statfs_t, f_fstypename) == (sizeof(long) == 4 ? 164 : 192));

inline auto
statfs(const char *path, statfs_t &buf) -> i32
{
  return static_cast<i32>(micron::syscall(SYS___statvfs190, path, &buf, 1));
}

inline auto
fstatfs(i32 fd, statfs_t &buf) -> i32
{
  return static_cast<i32>(micron::syscall(SYS___fstatvfs190, fd, &buf, 1));
}

inline constexpr int mnt_nowait = 2;

inline constexpr u64 st_rdonly = 0x0000000000000001;
inline constexpr u64 st_synchronous = 0x0000000000000002;
inline constexpr u64 st_noexec = 0x0000000000000004;
inline constexpr u64 st_nosuid = 0x0000000000000008;
inline constexpr u64 st_union = 0x0000000000000020;
inline constexpr u64 st_async = 0x0000000000000040;
inline constexpr u64 st_softdep = 0x80000000;
inline constexpr u64 st_nosymfollow = 0x0000000000400000;
inline constexpr u64 st_acls = 0x800;
inline constexpr u64 st_noatime = 0x4000000;
inline constexpr u64 st_suj = 0x0000000100000000;
inline constexpr u64 st_local = 0x0000000000001000;
inline constexpr u64 st_quota = 0x0000000000002000;

};      // namespace posix
};      // namespace micron
