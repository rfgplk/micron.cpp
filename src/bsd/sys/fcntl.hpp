//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../syscall.hpp"
#include "../../types.hpp"
#include "../sys/types.hpp"

#include "../io/fd.hpp"

namespace micron
{

namespace posix
{

inline constexpr auto __fcntl_nr = SYS_fcntl;

template<typename... Args>
auto
fcntl(i32 fd, i32 cmd, Args &&...args) -> i32
{
  return static_cast<i32>(micron::syscall(__fcntl_nr, fd, cmd, args...));
}

inline auto
fadvise(i32 fd, posix::off_t offset, posix::off_t len, i32 advice) -> i32
{
  const auto r = micron::syscall(SYS_posix_fadvise, fd, offset, len, advice);
  return static_cast<i32>(r > 0 ? -r : r);
}

inline auto
fadvise(fd_t fd, posix::off_t offset, posix::off_t len, i32 advice) -> i32
{
  const auto r = micron::syscall(SYS_posix_fadvise, fd.fd, offset, len, advice);
  return static_cast<i32>(r > 0 ? -r : r);
}

template<typename... Args>
auto
fcntl(fd_t fd, i32 cmd, Args &&...args)
{
  return micron::syscall(__fcntl_nr, fd.fd, cmd, args...);
}

struct flock_t {
  off64_t l_start;
  off64_t l_end;
  pid_t l_pid;
  i16 l_type;
  i16 l_whence;
  i32 l_sysid;
};

inline constexpr i32 at_fdcwd = -100;
inline constexpr i32 at_eaccess = 0x0100;
inline constexpr i32 at_symlink_nofollow = 0x0200;
inline constexpr i32 at_symlink_follow = 0x0400;
inline constexpr i32 at_removedir = 0x0800;
inline constexpr i32 at_resolve_beneath = 0x2000;
inline constexpr i32 at_empty_path = 0x4000;
inline constexpr i32 at_rename_noreplace = 0x0001;
inline constexpr i32 at_rename_exchange = 0x0002;

constexpr i32 read_ok = 4;
constexpr i32 write_ok = 2;
constexpr i32 exe_ok = 1;
constexpr i32 execute_ok = 1;
constexpr i32 file_ok = 0;
constexpr i32 access_ok = 0;

inline constexpr i32 o_rdonly = 0x0000;
inline constexpr i32 o_wronly = 0x0001;
inline constexpr i32 o_rdwr = 0x0002;
inline constexpr i32 o_accmode = 0x0003;
inline constexpr i32 o_nonblock = 0x0004;
inline constexpr i32 o_append = 0x0008;
inline constexpr i32 o_shlock = 0x0010;
inline constexpr i32 o_exlock = 0x0020;
inline constexpr i32 o_async = 0x0040;
inline constexpr i32 o_fsync = 0x0080;
inline constexpr i32 o_sync = 0x0080;
inline constexpr i32 o_nofollow = 0x0100;
inline constexpr i32 o_creat = 0x0200;
inline constexpr i32 o_trunc = 0x0400;
inline constexpr i32 o_excl = 0x0800;
inline constexpr i32 o_noctty = 0x8000;
inline constexpr i32 o_direct = 0x00010000;
inline constexpr i32 o_directory = 0x00020000;
inline constexpr i32 o_exec = 0x00040000;
inline constexpr i32 o_tty_init = 0x00080000;
inline constexpr i32 o_cloexec = 0x00100000;
inline constexpr i32 o_verify = 0x00200000;
inline constexpr i32 o_path = 0x00400000;
inline constexpr i32 o_resolve_beneath = 0x00800000;
inline constexpr i32 o_dsync = 0x01000000;
inline constexpr i32 o_empty_path = 0x02000000;
inline constexpr i32 o_namedattr = 0x04000000;
inline constexpr i32 o_clofork = 0x08000000;
inline constexpr i32 f_dupfd = 0;
inline constexpr i32 f_getfd = 1;
inline constexpr i32 f_setfd = 2;
inline constexpr i32 f_getfl = 3;
inline constexpr i32 f_setfl = 4;
inline constexpr i32 f_getown = 5;
inline constexpr i32 f_setown = 6;
inline constexpr i32 f_ogetlk = 7;
inline constexpr i32 f_osetlk = 8;
inline constexpr i32 f_osetlkw = 9;
inline constexpr i32 f_dup2fd = 10;
inline constexpr i32 f_getlk = 11;
inline constexpr i32 f_setlk = 12;
inline constexpr i32 f_setlkw = 13;
inline constexpr i32 f_setlk_remote = 14;
inline constexpr i32 f_readahead = 15;
inline constexpr i32 f_rdahead = 16;
inline constexpr i32 f_dupfd_cloexec = 17;
inline constexpr i32 f_dup2fd_cloexec = 18;
inline constexpr i32 f_add_seals = 19;
inline constexpr i32 f_get_seals = 20;
inline constexpr i32 f_isunionstack = 21;
inline constexpr i32 f_kinfo = 22;
inline constexpr i32 f_dupfd_clofork = 23;
inline constexpr i32 f_dup3fd = 24;
inline constexpr i32 f_dup3fd_shift = 16;
inline constexpr i32 f_seal_seal = 0x0001;
inline constexpr i32 f_seal_shrink = 0x0002;
inline constexpr i32 f_seal_grow = 0x0004;
inline constexpr i32 f_seal_write = 0x0008;
inline constexpr i32 f_rdlck = 1;
inline constexpr i32 f_unlck = 2;
inline constexpr i32 f_wrlck = 3;
inline constexpr i32 f_unlcksys = 4;
inline constexpr i32 f_cancel = 5;
inline constexpr i32 f_wait = 0x010;
inline constexpr i32 f_flock = 0x020;
inline constexpr i32 f_posix = 0x040;
inline constexpr i32 f_remote = 0x080;
inline constexpr i32 f_nointr = 0x100;
inline constexpr i32 f_firstopen = 0x200;
inline constexpr i32 o_create = o_creat;
inline constexpr i32 o_largefile = 0;
inline constexpr i32 o_ndelay = o_nonblock;
constexpr i32 fd_cloexec = 1;      // FD_CLOEXEC

constexpr u32 splice_f_move = 1;          // SPLICE_F_MOVE
constexpr u32 splice_f_nonblock = 2;      // SPLICE_F_NONBLOCK
constexpr u32 splice_f_more = 4;          // SPLICE_F_MORE
constexpr u32 splice_f_gift = 8;          // SPLICE_F_GIFT

inline constexpr i32 fadv_normal = 0;          // no specific advice
inline constexpr i32 fadv_random = 1;          // expect random access
inline constexpr i32 fadv_sequential = 2;      // expect sequential access
inline constexpr i32 fadv_willneed = 3;        // prefetch
inline constexpr i32 fadv_dontneed = 4;        // drop from page cache
inline constexpr i32 fadv_noreuse = 5;         // access once

};      // namespace posix
};      // namespace micron
