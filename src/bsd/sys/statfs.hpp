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
  u32 f_version, f_type;
  u64 f_flags, f_bsize, f_iosize, f_blocks, f_bfree;
  i64 f_bavail;
  u64 f_files;
  i64 f_ffree;
  u64 f_syncwrites, f_asyncwrites, f_syncreads, f_asyncreads;
  u32 f_nvnodelistsize, f_spare0;
  u64 f_spare[9];
  u32 f_namemax, f_owner;
  i32 f_fsid[2];
  char f_charspare[80], f_fstypename[16], f_mntfromname[1024], f_mntonname[1024];
};
static_assert(sizeof(statfs_t) == 2344);

inline auto
statfs(const char *path, statfs_t &buf) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_statfs, path, &buf));
}

inline auto
fstatfs(i32 fd, statfs_t &buf) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_fstatfs, fd, &buf));
}

inline constexpr int mnt_nowait = 2;

inline constexpr u64 st_rdonly = 0x0000000000000001;
inline constexpr u64 st_synchronous = 0x0000000000000002;
inline constexpr u64 st_noexec = 0x0000000000000004;
inline constexpr u64 st_nosuid = 0x0000000000000008;
inline constexpr u64 st_union = 0x0000000000000020;
inline constexpr u64 st_async = 0x0000000000000040;
inline constexpr u64 st_softdep = 0x0000000000200000;
inline constexpr u64 st_nosymfollow = 0x0000000000400000;
inline constexpr u64 st_acls = 0x0000000008000000;
inline constexpr u64 st_noatime = 0x0000000010000000;
inline constexpr u64 st_suj = 0x0000000100000000;
inline constexpr u64 st_local = 0x0000000000001000;
inline constexpr u64 st_quota = 0x0000000000002000;

};      // namespace posix
};      // namespace micron
