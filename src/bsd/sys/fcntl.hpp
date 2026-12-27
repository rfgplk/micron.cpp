//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../errno.hpp"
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
  if ( cmd < 0 ) return -error::op_not_supported;
  return static_cast<i32>(micron::syscall(__fcntl_nr, fd, cmd, args...));
}

inline auto
fadvise(i32 fd, posix::off_t offset, posix::off_t len, i32 advice) -> i32
{
  const auto r = micron::syscall(SYS___posix_fadvise50, fd, 0, offset, len, advice);
  return static_cast<i32>(r > 0 ? -r : r);
}

inline auto
fadvise(fd_t fd, posix::off_t offset, posix::off_t len, i32 advice) -> i32
{
  const auto r = micron::syscall(SYS___posix_fadvise50, fd.fd, 0, offset, len, advice);
  return static_cast<i32>(r > 0 ? -r : r);
}

template<typename... Args>
auto
fcntl(fd_t fd, i32 cmd, Args &&...args)
{
  if ( cmd < 0 ) return -static_cast<long>(error::op_not_supported);
  return micron::syscall(__fcntl_nr, fd.fd, cmd, args...);
}

struct flock_t {
  off64_t l_start;
  off64_t l_end;
  pid_t l_pid;
  i16 l_type;
  i16 l_whence;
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

inline constexpr i32 o_rdonly = 0x00000000;
inline constexpr i32 o_wronly = 0x00000001;
inline constexpr i32 o_rdwr = 0x00000002;
inline constexpr i32 o_accmode = 0x00000003;
inline constexpr i32 o_nonblock = 0x00000004;
inline constexpr i32 o_append = 0x00000008;
inline constexpr i32 o_shlock = 0x00000010;
inline constexpr i32 o_exlock = 0x00000020;
inline constexpr i32 o_async = 0x00000040;
inline constexpr i32 o_fsync = 0x0080;
inline constexpr i32 o_sync = 0x00000080;
inline constexpr i32 o_nofollow = 0x00000100;
inline constexpr i32 o_creat = 0x00000200;
inline constexpr i32 o_trunc = 0x00000400;
inline constexpr i32 o_excl = 0x00000800;
inline constexpr i32 o_noctty = 0x00008000;
inline constexpr i32 o_direct = 0x00080000;
inline constexpr i32 o_directory = 0x00200000;
inline constexpr i32 o_exec = 0x04000000;
inline constexpr i32 o_tty_init = 0x10000000;
inline constexpr i32 o_cloexec = 0x00400000;
inline constexpr i32 o_verify = 0x20000000;
inline constexpr i32 o_path = o_rdonly;
inline constexpr i32 o_resolve_beneath = 0x40000000;
inline constexpr i32 o_dsync = 0x00010000;
inline constexpr i32 o_empty_path = 0x1000;
inline constexpr i32 o_namedattr = 0x2000;
inline constexpr i32 o_clofork = 0x08000000;
inline constexpr i32 o_rsync = 0x00020000;
inline constexpr i32 o_search = 0x00800000;
inline constexpr i32 o_nosigpipe = 0x01000000;
inline constexpr i32 o_regular = 0x02000000;
inline constexpr i32 __unsupported_open = o_tty_init | o_verify | o_resolve_beneath | o_empty_path | o_namedattr;
inline constexpr i32 f_closem = 10;
inline constexpr i32 f_maxfd = 11;
inline constexpr i32 f_getnosigpipe = 13;
inline constexpr i32 f_setnosigpipe = 14;
inline constexpr i32 f_getpath = 15;
inline constexpr i32 f_dupfd_cloboth = 19;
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
inline constexpr i32 f_dup2fd = -1;
inline constexpr i32 f_getlk = 7;
inline constexpr i32 f_setlk = 8;
inline constexpr i32 f_setlkw = 9;
inline constexpr i32 f_setlk_remote = -1;
inline constexpr i32 f_readahead = -1;
inline constexpr i32 f_rdahead = -1;
inline constexpr i32 f_dupfd_cloexec = 12;
inline constexpr i32 f_dup2fd_cloexec = -1;
inline constexpr i32 f_add_seals = 16;
inline constexpr i32 f_get_seals = 17;
inline constexpr i32 f_isunionstack = -1;
inline constexpr i32 f_kinfo = -1;
inline constexpr i32 f_dupfd_clofork = 18;
inline constexpr i32 f_dup3fd = -1;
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

inline constexpr i32 fadv_normal = 0;          // no specific advice
inline constexpr i32 fadv_random = 1;          // expect random access
inline constexpr i32 fadv_sequential = 2;      // expect sequential access
inline constexpr i32 fadv_willneed = 3;        // prefetch
inline constexpr i32 fadv_dontneed = 4;        // drop from page cache
inline constexpr i32 fadv_noreuse = 5;         // access once

};      // namespace posix
};      // namespace micron
