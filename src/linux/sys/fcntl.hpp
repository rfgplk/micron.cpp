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

#if defined(__micron_arch_width_32)
inline constexpr auto __fcntl_nr = SYS_fcntl64;      // flock_t carries two off64_t fields
#else
inline constexpr auto __fcntl_nr = SYS_fcntl;
#endif

template<typename... Args>
auto
fcntl(i32 fd, i32 cmd, Args &&...args) -> i32
{
  return static_cast<i32>(micron::syscall(__fcntl_nr, fd, cmd, args...));
}

inline auto
fadvise(i32 fd, posix::off_t offset, posix::off_t len, i32 advice) -> i32
{
#if defined(__micron_arch_amd64) || defined(__micron_arch_arm64)
  return static_cast<i32>(micron::syscall(SYS_fadvise64, fd, offset, len, advice));
#elif defined(__micron_arch_arm32)
  return static_cast<i32>(micron::syscall(SYS_arm_fadvise64_64, fd, advice, static_cast<i64>(offset), static_cast<i64>(len)));
#elif defined(__micron_arch_x86)
  return static_cast<i32>(micron::syscall(SYS_fadvise64_64, fd, static_cast<i64>(offset), static_cast<i64>(len), advice));
#else
#error "fadvise: unsupported architecture"
#endif
}

inline auto
fadvise(fd_t fd, posix::off_t offset, posix::off_t len, i32 advice) -> i32
{
#if defined(__micron_arch_amd64) || defined(__micron_arch_arm64)
  return static_cast<i32>(micron::syscall(SYS_fadvise64, fd.fd, offset, len, advice));
#elif defined(__micron_arch_arm32)
  return static_cast<i32>(micron::syscall(SYS_arm_fadvise64_64, fd.fd, advice, static_cast<i64>(offset), static_cast<i64>(len)));
#elif defined(__micron_arch_x86)
  return static_cast<i32>(micron::syscall(SYS_fadvise64_64, fd.fd, static_cast<i64>(offset), static_cast<i64>(len), advice));
#else
#error "fadvise: unsupported architecture"
#endif
}

template<typename... Args>
auto
fcntl(fd_t fd, i32 cmd, Args &&...args)
{
  return micron::syscall(__fcntl_nr, fd.fd, cmd, args...);
}

struct flock_t {
  i16 l_type;
  i16 l_whence;
  posix::off64_t l_start;
  posix::off64_t l_end;
  posix::pid_t l_pid;
};

constexpr i32 at_fdcwd = -100;
constexpr i32 at_symlink_nofollow = 0x100;
constexpr i32 at_removedir = 0x200;
constexpr i32 at_symlink_follow = 0x400;
constexpr i32 at_no_automount = 0x800;
constexpr i32 at_empty_path = 0x1000;
constexpr i32 at_statx_sync_type = 0x6000;
constexpr i32 at_statx_sync_as_stat = 0x0000;
constexpr i32 at_statx_force_sync = 0x2000;
constexpr i32 at_statx_dont_sync = 0x4000;
constexpr i32 at_recursive = 0x8000;
constexpr i32 at_eaccess = 0x200;

constexpr i32 read_ok = 4;
constexpr i32 write_ok = 2;
constexpr i32 exe_ok = 1;
constexpr i32 execute_ok = 1;
constexpr i32 file_ok = 0;
constexpr i32 access_ok = 0;

// WARNING: O_DIRECTORY / O_NOFOLLOW / O_DIRECT / O_LARGEFILE are encoded with DIFFERENT bit values depending on the kernel ABI
//
// arm64 belongs with arm32
#if defined(__micron_arch_arm32) || defined(__micron_arch_arm64)
constexpr i32 o_direct = 0200000;                         // 0x10000
constexpr i32 o_directory = 040000;                       // 0x4000
constexpr i32 o_tmpfile = (020000000 | o_directory);      // __O_TMPFILE | O_DIRECTORY
constexpr i32 o_nofollow = 0100000;                       // 0x8000
#if defined(__micron_arch_width_64)
constexpr i32 o_largefile = 00;      // LP64: large files are the default
#else
constexpr i32 o_largefile = 0400000;      // 0x20000 (ILP32: must be requested)
#endif
#else
// asm-generic encoding: amd64, i386 (and riscv, ...)
constexpr i32 o_direct = 040000;                          // 0x4000
constexpr i32 o_directory = 0200000;                      // 0x10000
constexpr i32 o_tmpfile = (020000000 | o_directory);      // __O_TMPFILE | O_DIRECTORY
constexpr i32 o_nofollow = 0400000;                       // 0x20000
#if defined(__micron_arch_width_64)
constexpr i32 o_largefile = 00;      // LP64: large files are the default
#else
constexpr i32 o_largefile = 0100000;      // 0x8000 (i386 / asm-generic ILP32)
#endif
#endif
constexpr i32 o_accmode = 03;
constexpr i32 o_rdonly = 00;
constexpr i32 o_wronly = 01;
constexpr i32 o_rdwr = 02;
constexpr i32 o_create = 0100;
constexpr i32 o_excl = 0200;
constexpr i32 o_noctty = 0400;
constexpr i32 o_trunc = 01000;
constexpr i32 o_append = 02000;
constexpr i32 o_nonblock = 04000;
constexpr i32 o_ndelay = o_nonblock;
constexpr i32 o_sync = 04010000;
constexpr i32 o_fsync = o_sync;
constexpr i32 o_async = 020000;
constexpr i32 o_cloexec = 02000000;      // same on x86 and asm-generic
constexpr i32 o_noatime = 01000000;
constexpr i32 o_path = 010000000;
constexpr i32 o_dsync = 010000;

constexpr i32 f_dupfd = 0;
constexpr i32 f_dupfd_cloexec = 1030;
constexpr i32 f_getfd = 1;
constexpr i32 f_setfd = 2;
constexpr i32 f_getfl = 3;
constexpr i32 f_setfl = 4;
#if defined(__micron_arch_width_32)
constexpr i32 f_getlk = 12;       // F_GETLK64
constexpr i32 f_setlk = 13;       // F_SETLK64
constexpr i32 f_setlkw = 14;      // F_SETLKW64
#else
constexpr i32 f_getlk = 5;
constexpr i32 f_setlk = 6;
constexpr i32 f_setlkw = 7;
#endif
constexpr i32 f_setown = 8;
constexpr i32 f_getown = 9;
constexpr i32 f_setsig = 10;
constexpr i32 f_getsig = 11;
constexpr i32 f_getlk64 = f_getlk;
constexpr i32 f_setlk64 = f_setlk;
constexpr i32 f_setlkw64 = f_setlkw;
constexpr i32 f_setown_ex = 15;
constexpr i32 f_getown_ex = 16;

constexpr i32 f_setpipe_sz = 1031;      // F_SETPIPE_SZ (F_LINUX_SPECIFIC_BASE + 7)
constexpr i32 f_getpipe_sz = 1032;      // F_GETPIPE_SZ (F_LINUX_SPECIFIC_BASE + 8)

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
