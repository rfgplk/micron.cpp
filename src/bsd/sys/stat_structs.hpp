//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__arch.hpp"
#include "../../types.hpp"
#include "../sys/types.hpp"

#include "time.hpp"

namespace micron
{
namespace posix
{
constexpr i32 __format_mask = 0170000; /* These bits determine file type.  */

/* File types.  */
constexpr i32 inode_dir = 0040000;  /* Directory.  */
constexpr i32 inode_char = 0020000; /* Character device.  */
constexpr i32 inode_blck = 0060000; /* Block device.  */
constexpr i32 inode_reg = 0100000;  /* Regular file.  */
constexpr i32 inode_fifo = 0010000; /* FIFO.  */
constexpr i32 inode_link = 0120000; /* Symbolic link.  */
constexpr i32 inode_sock = 0140000; /* Socket.  */

/* Protection bits.  */

constexpr i32 s_isuid = 04000; /* Set user ID on execution.  */
constexpr i32 s_isgid = 02000; /* Set group ID on execution.  */
constexpr i32 s_isvtx = 01000; /* Save swapped text after use (sticky).  */
constexpr i32 s_iread = 0400;  /* Read by owner.  */
constexpr i32 s_iwrite = 0200; /* Write by owner.  */
constexpr i32 s_iexec = 0100;  /* Execute by owner.  */

constexpr i32 s_irusr = s_iread;  /* Read by owner.  */
constexpr i32 s_iwusr = s_iwrite; /* Write by owner.  */
constexpr i32 s_ixusr = s_iexec;  /* Execute by owner.  */
/* Read, write, and execute by owner.  */
constexpr i32 s_irwxu = (s_iread | s_iwrite | s_iexec);

constexpr i32 s_irgrp = (s_irusr >> 3); /* Read by group.  */
constexpr i32 s_iwgrp = (s_iwusr >> 3); /* Write by group.  */
constexpr i32 s_ixgrp = (s_ixusr >> 3); /* Execute by group.  */
/* Read, write, and execute by group.  */
constexpr i32 s_irwxg = (s_irwxu >> 3);

constexpr i32 s_iroth = (s_irgrp >> 3); /* Read by others.  */
constexpr i32 s_iwoth = (s_iwgrp >> 3); /* Write by others.  */
constexpr i32 s_ixoth = (s_ixgrp >> 3); /* Execute by others.  */
/* Read, write, and execute by others.  */
constexpr i32 s_irwxo = (s_irwxg >> 3);

// legacy consts, keeping them around for backwards compatibility

constexpr i32 S_IFMT = 0170000; /* These bits determine file type.  */

/* File types.  */
constexpr i32 S_IFDIR = 0040000;  /* Directory.  */
constexpr i32 S_IFCHR = 0020000;  /* Character device.  */
constexpr i32 S_IFBLK = 0060000;  /* Block device.  */
constexpr i32 S_IFREG = 0100000;  /* Regular file.  */
constexpr i32 S_IFIFO = 0010000;  /* FIFO.  */
constexpr i32 S_IFLNK = 0120000;  /* Symbolic link.  */
constexpr i32 S_IFSOCK = 0140000; /* Socket.  */

/* Protection bits.  */

constexpr i32 S_ISUID = 04000; /* Set user ID on execution.  */
constexpr i32 S_ISGID = 02000; /* Set group ID on execution.  */
constexpr i32 S_ISVTX = 01000; /* Save swapped text after use (sticky).  */
constexpr i32 S_IREAD = 0400;  /* Read by owner.  */
constexpr i32 S_IWRITE = 0200; /* Write by owner.  */
constexpr i32 S_IEXEC = 0100;  /* Execute by owner.  */

constexpr i32 S_IRUSR = S_IREAD;  /* Read by owner.  */
constexpr i32 S_IWUSR = S_IWRITE; /* Write by owner.  */
constexpr i32 S_IXUSR = S_IEXEC;  /* Execute by owner.  */
/* Read, write, and execute by owner.  */
constexpr i32 S_IRWXU = (S_IREAD | S_IWRITE | S_IEXEC);

constexpr i32 S_IRGRP = (S_IRUSR >> 3); /* Read by group.  */
constexpr i32 S_IWGRP = (S_IWUSR >> 3); /* Write by group.  */
constexpr i32 S_IXGRP = (S_IXUSR >> 3); /* Execute by group.  */
/* Read, write, and execute by group.  */
constexpr i32 S_IRWXG = (S_IRWXU >> 3);

constexpr i32 S_IROTH = (S_IRGRP >> 3); /* Read by others.  */
constexpr i32 S_IWOTH = (S_IWGRP >> 3); /* Write by others.  */
constexpr i32 S_IXOTH = (S_IXGRP >> 3); /* Execute by others.  */
/* Read, write, and execute by others.  */
constexpr i32 S_IRWXO = (S_IRWXG >> 3);

struct stat_t {
  u64 st_dev, st_ino, st_nlink;
  u16 st_mode;
  i16 st_bsdflags;
  uid_t st_uid;
  gid_t st_gid;
  i32 __pad;
  u64 st_rdev;
#if defined(__micron_arch_x86)
  i32 st_atim_ext;
  timespec_t st_atim;
  i32 st_mtim_ext;
  timespec_t st_mtim;
  i32 st_ctim_ext;
  timespec_t st_ctim;
  i32 st_btim_ext;
  timespec_t st_birthtim;
#else
  timespec_t st_atim, st_mtim, st_ctim, st_birthtim;
#endif
  i64 st_size, st_blocks;
  i32 st_blksize;
  u32 st_flags;
  u64 st_gen, st_filerev, st_spare[9];
};
static_assert(sizeof(stat_t) == (sizeof(long) == 4 ? 208 : 224) && __builtin_offsetof(stat_t, st_size) == (sizeof(long) == 4 ? 96 : 112));
using stat64_t = stat_t;
#define st_atime st_atim.tv_sec
#define st_mtime st_mtim.tv_sec
#define st_ctime st_ctim.tv_sec

};      // namespace posix
};      // namespace micron
