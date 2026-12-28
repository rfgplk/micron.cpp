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

// 64-bit explicit, amd64 native layout
#if defined(__micron_arch_amd64)
struct stat_t {
  posix::dev_t st_dev;     /* Device.  */
  posix::ino64_t st_ino;   /* File serial number.  */
  posix::nlink_t st_nlink; /* Link count.  */

  posix::mode_t st_mode; /* File mode.  */
  posix::uid_t st_uid;   /* User ID of the file’s owner.  */
  posix::gid_t st_gid;   /* Group ID of the file’s group. */
  i32 __pad0;
  posix::dev_t st_rdev;        /* Device number, if device.  */
  posix::off64_t st_size;      /* Size of file, in bytes.  */
  posix::blksize_t st_blksize; /* Optimal block size for I/O.  */

  posix::blkcnt_t st_blocks; /* Number of 512-byte blocks allocated. */

  // NOTE: was using pthread linked timespec instead of time.hpp defined timespec_t
  struct timespec_t st_atim;    /* Time of last access.  */
  struct timespec_t st_mtim;    /* Time of last modification.  */
  struct timespec_t st_ctim;    /* Time of last status change.  */
#define st_atime st_atim.tv_sec /* Backward compatibility.  */
#define st_mtime st_mtim.tv_sec
#define st_ctime st_ctim.tv_sec

  __syscall_slong_type __glibc_reserved[3];      // micron's typedef (not glibc's __syscall_slong_t) for freestanding

  bool
  operator!=(const stat_t &o) const
  {
    return micron::memcmp<byte>(this, &o,
                                static_cast<u64>(__builtin_offsetof(__typeof__(*this), st_blksize) - __builtin_offsetof(__typeof__(*this), st_dev)));
  }

  bool
  operator==(const stat_t &o) const
  {
    return !micron::memcmp<byte>(this, &o,
                                 static_cast<u64>(__builtin_offsetof(__typeof__(*this), st_blksize) - __builtin_offsetof(__typeof__(*this), st_dev)));
  }
};

// 64-bit explicit, aarch64 / asm-generic layout
#elif defined(__micron_syscall_generic)
struct stat_t {
  posix::dev_t st_dev;   /* Device.  */
  posix::ino64_t st_ino; /* File serial number.  */

  __u32_type st_mode;  /* File mode (kernel uses unsigned int, not ulong).  */
  __u32_type st_nlink; /* Link count (kernel uses unsigned int).  */

  posix::uid_t st_uid; /* User ID of the file’s owner.  */
  posix::gid_t st_gid; /* Group ID of the file’s group. */

  posix::dev_t st_rdev; /* Device number, if device.  */
  __syscall_ulong_type __pad1;
  posix::off64_t st_size; /* Size of file, in bytes.  */

  __s32_type st_blksize; /* Optimal block size (kernel uses int).  */
  __s32_type __pad2;

  posix::blkcnt_t st_blocks; /* Number of 512-byte blocks allocated. */

  struct timespec_t st_atim; /* Time of last access.  */
  struct timespec_t st_mtim; /* Time of last modification.  */
  struct timespec_t st_ctim; /* Time of last status change.  */
#define st_atime st_atim.tv_sec /* Backward compatibility.  */
#define st_mtime st_mtim.tv_sec
#define st_ctime st_ctim.tv_sec

  __u32_type __unused4;
  __u32_type __unused5;

  bool
  operator!=(const stat_t &o) const
  {
    return micron::memcmp<byte>(this, &o, __builtin_offsetof(__typeof__(*this), st_blksize) - __builtin_offsetof(__typeof__(*this), st_dev));
  }

  bool
  operator==(const stat_t &o) const
  {
    return !micron::memcmp<byte>(this, &o, __builtin_offsetof(__typeof__(*this), st_blksize) - __builtin_offsetof(__typeof__(*this), st_dev));
  }
};

// 32-bit explicit (arm32 EABI and x86/i386 share the same stat64 layout)
#elif defined(__micron_arch_arm32) || defined(__micron_arch_x86)
// ARCH
/*
struct stat_t {
  dev_t st_dev;
  unsigned short int __pad1;
  ino_t st_ino;
  mode_t st_mode;
  nlink_t st_nlink;
  uid_t st_uid;
  gid_t st_gid;
  dev_t st_rdev;
  unsigned short int __pad2;
  off_t st_size;
  blksize_t st_blksize;
  blkcnt_t st_blocks;
  struct timespec_t st_atime;
  struct timespec_t st_mtime;
  struct timespec_t st_ctime;
  unsigned long int __glibc_reserved4;
  unsigned long int __glibc_reserved5;

  bool
  operator!=(const stat_t &o) const
  {
    // NOTE: addr_t != dev_t
    return micron::memcmp<byte>(this, &o, __builtin_offsetof(__typeof__(*this), st_blksize) - __builtin_offsetof(__typeof__(*this), st_dev));
  }

  bool
  operator==(const stat_t &o) const
  {
    // NOTE: addr_t != dev_t
    return !micron::memcmp<byte>(this, &o, __builtin_offsetof(__typeof__(*this), st_blksize) - __builtin_offsetof(__typeof__(*this), st_dev));
  }
};
*/
struct stat64_t {
  dev_t st_dev;
  unsigned short int __pad1;
  ino_t __st_ino;
  mode_t st_mode;
  nlink_t st_nlink;
  uid_t st_uid;
  gid_t st_gid;
  dev_t st_rdev;
  unsigned short int __pad2;
  off64_t st_size;
  blksize_t st_blksize;
  __blkcnt64_t_type st_blocks;
  struct timespec_t st_atim;
  struct timespec_t st_mtim;
  struct timespec_t st_ctim;
#define st_atime st_atim.tv_sec /* Backward compatibility.  */
#define st_mtime st_mtim.tv_sec
#define st_ctime st_ctim.tv_sec
  ino64_t st_ino;

  bool
  operator!=(const stat64_t &o) const
  {
    // NOTE: addr_t != dev_t
    return micron::memcmp<byte>(this, &o, __builtin_offsetof(__typeof__(*this), st_blksize) - __builtin_offsetof(__typeof__(*this), st_dev));
  }

  bool
  operator==(const stat64_t &o) const
  {
    return !micron::memcmp<byte>(this, &o, __builtin_offsetof(__typeof__(*this), st_blksize) - __builtin_offsetof(__typeof__(*this), st_dev));
  }
};

using stat_t = stat64_t;

#endif

// Linux 4.11+
struct statx_timestamp_t {
  i64 tv_sec;
  u32 tv_nsec;
  i32 __reserved;
};

struct statx_t {
  u32 stx_mask;            // bitmask of STATX_* indicating which fields are valid
  u32 stx_blksize;         // preferred I/O block size
  u64 stx_attributes;      // STATX_ATTR_* flags
  u32 stx_nlink;
  u32 stx_uid;
  u32 stx_gid;
  u16 stx_mode;      // file type + permission bits
  u16 __spare0[1];
  u64 stx_ino;
  u64 stx_size;
  u64 stx_blocks;      // 512-byte blocks allocated
  u64 stx_attributes_mask;
  statx_timestamp_t stx_atime;
  statx_timestamp_t stx_btime;      // birth/creation time
  statx_timestamp_t stx_ctime;
  statx_timestamp_t stx_mtime;
  u32 stx_rdev_major;
  u32 stx_rdev_minor;
  u32 stx_dev_major;
  u32 stx_dev_minor;
  u64 stx_mnt_id;
  u32 stx_dio_mem_align;
  u32 stx_dio_offset_align;
  u64 __spare3[12];
};

// STATX_* request mask (statx 4th arg)
constexpr u32 statx_type = 0x00000001U;
constexpr u32 statx_mode = 0x00000002U;
constexpr u32 statx_nlink = 0x00000004U;
constexpr u32 statx_uid = 0x00000008U;
constexpr u32 statx_gid = 0x00000010U;
constexpr u32 statx_atime = 0x00000020U;
constexpr u32 statx_mtime = 0x00000040U;
constexpr u32 statx_ctime = 0x00000080U;
constexpr u32 statx_ino = 0x00000100U;
constexpr u32 statx_size = 0x00000200U;
constexpr u32 statx_blocks = 0x00000400U;
constexpr u32 statx_basic_stats = 0x000007ffU;
constexpr u32 statx_btime = 0x00000800U;
constexpr u32 statx_mnt_id = 0x00001000U;
constexpr u32 statx_all = 0x00000fffU;

};      // namespace posix
};      // namespace micron
