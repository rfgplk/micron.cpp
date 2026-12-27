//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../memory/addr.hpp"

#include "../../errno.hpp"
#include "../../kernel.hpp"
#include "../../syscall.hpp"
#include "../sys/fcntl.hpp"
#include "../sys/stat.hpp"

#include "../../types.hpp"
#include "../sys/types.hpp"

#include "io_structs.hpp"

#include "fd.hpp"

//%%%%%%%%%%%%%%%%%%%%%%%%%%%
// syscalls go here

namespace micron
{
// specifically in here, they are declared posix, in ../io.hpp they're propagated to micron
namespace posix
{

// these structs need to be here so we can use them for the syscall overloads
template<typename P>
max_t
read(i32 fd, P *buf, usize cnt)
{
  return micron::syscall(SYS_read, fd, micron::voidify(buf), cnt);
}

template<typename P>
max_t
write(i32 fd, P *buf, usize cnt)
{
  return micron::syscall(SYS_write, fd, micron::voidify(buf), cnt);
}

template<typename P>
max_t
read(i32 fd, P &buf, usize cnt)
{
  return micron::syscall(SYS_read, fd, micron::real_addr_as<byte>(buf), cnt);
}

template<typename P>
max_t
write(i32 fd, P &buf, usize cnt)
{
  return micron::syscall(SYS_write, fd, micron::real_addr_as<byte>(buf), cnt);
}

template<typename P>
max_t
read(fd_t fd, P *buf, usize cnt)
{
  return micron::syscall(SYS_read, fd.fd, micron::voidify(buf), cnt);
}

template<typename P>
max_t
write(fd_t fd, P *buf, usize cnt)
{
  return micron::syscall(SYS_write, fd.fd, micron::voidify(buf), cnt);
}

template<typename P>
max_t
read(fd_t fd, P &buf, usize cnt)
{
  return micron::syscall(SYS_read, fd.fd, micron::real_addr_as<byte>(buf), cnt);
}

template<typename P>
max_t
write(fd_t fd, P &buf, usize cnt)
{
  return micron::syscall(SYS_write, fd.fd, micron::real_addr_as<byte>(buf), cnt);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// positionals
//
// WARNING: SYS_pread and SYS_pwrite take a 64bit loff_t
// promoting off_t to i64 keeps amd64 unchanged and on arm32 lets the syscall layers 64bit splitter route the value through the
// even aligned register pair the kernel expects; otherwise the high half is whatever was left in the next register

template<typename P>
max_t
pread(i32 fd, P *buf, usize cnt, off64_t offset)
{
  return micron::syscall(SYS_pread, fd, micron::voidify(buf), cnt, 0, static_cast<i64>(offset));
}

template<typename P>
max_t
pwrite(i32 fd, P *buf, usize cnt, off64_t offset)
{
  return micron::syscall(SYS_pwrite, fd, micron::voidify(buf), cnt, 0, static_cast<i64>(offset));
}

template<typename P>
max_t
pread(fd_t fd, P *buf, usize cnt, off64_t offset)
{
  return micron::syscall(SYS_pread, fd.fd, micron::voidify(buf), cnt, 0, static_cast<i64>(offset));
}

template<typename P>
max_t
pwrite(fd_t fd, P *buf, usize cnt, off64_t offset)
{
  return micron::syscall(SYS_pwrite, fd.fd, micron::voidify(buf), cnt, 0, static_cast<i64>(offset));
}

//%%%%%%%%%%%%%%%%%%%%%%%%%
// scatter/gathers

template<typename T>
max_t
writev(i32 fd, const iovec_t<T> &iov, i32 iovcnt)
{
  return micron::syscall(SYS_writev, fd, &iov, iovcnt);
}

template<typename T>
max_t
readv(i32 fd, iovec_t<T> &iov, i32 iovcnt)
{
  return micron::syscall(SYS_readv, fd, &iov, iovcnt);
}

template<typename T>
max_t
preadv(i32 fd, const iovec_t<T> &iov, i32 iovcnt, off_t offset)
{
  return micron::syscall(SYS_preadv, fd, &iov, iovcnt, 0, offset);
}

template<typename T>
max_t
pwritev(i32 fd, iovec_t<T> &iov, i32 iovcnt, off_t offset)
{
  return micron::syscall(SYS_pwritev, fd, &iov, iovcnt, 0, offset);
}

template<typename T>
max_t
writev(fd_t fd, const iovec_t<T> &iov, i32 iovcnt)
{
  return micron::syscall(SYS_writev, fd.fd, &iov, iovcnt);
}

template<typename T>
max_t
readv(fd_t fd, iovec_t<T> &iov, i32 iovcnt)
{
  return micron::syscall(SYS_readv, fd.fd, &iov, iovcnt);
}

template<typename T>
max_t
preadv(fd_t fd, const iovec_t<T> &iov, i32 iovcnt, off_t offset)
{
  return micron::syscall(SYS_preadv, fd.fd, &iov, iovcnt, 0, offset);
}

template<typename T>
max_t
pwritev(fd_t fd, iovec_t<T> &iov, i32 iovcnt, off_t offset)
{
  return micron::syscall(SYS_pwritev, fd.fd, &iov, iovcnt, 0, offset);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// pipes

inline i32
pipe(i32 *fd)
{
  return static_cast<i32>(micron::syscall(SYS_pipe2, fd, 0));
}

inline i32
pipe2(i32 *fd, i32 a)
{
  return static_cast<i32>(micron::syscall(SYS_pipe2, fd, a));
}

struct pipe_pair {
  fd_t read_end;
  fd_t write_end;
};

inline pipe_pair
make_pipe(i32 flags = 0)
{
  i32 fds[2];
  i32 r = static_cast<i32>(micron::syscall(SYS_pipe2, fds, flags));
  if ( r < 0 ) return { fd_t{ r }, fd_t{ r } };
  return { fd_t{ fds[0] }, fd_t{ fds[1] } };
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// dups

inline i32
dup(i32 old)
{
  return static_cast<i32>(micron::syscall(SYS_dup, old));
}

inline i32
dup2(i32 old, i32 newfd)
{
  return static_cast<i32>(micron::syscall(SYS_dup2, old, newfd));
}

inline i32
dup3(i32 old, i32 newfd, i32 flags)
{
  if ( old == newfd || (flags & ~o_cloexec) ) return -error::invalid_arg;
  return static_cast<i32>(micron::syscall(SYS___dup3100, old, newfd, flags));
}

inline fd_t
dup(fd_t old)
{
  return fd_t{ static_cast<i32>(micron::syscall(SYS_dup, old.fd)) };
}

inline fd_t
dup2(fd_t old, fd_t newfd)
{
  return fd_t{ static_cast<i32>(micron::syscall(SYS_dup2, old.fd, newfd.fd)) };
}

inline fd_t
dup3(fd_t old, fd_t newfd, i32 flags)
{
  return fd_t{ dup3(old.fd, newfd.fd, flags) };
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// closes

inline auto
close(i32 fd)
{
  return static_cast<i32>(micron::syscall(SYS_close, fd));
}

inline auto
close(fd_t &fd)
{
  i32 r = static_cast<i32>(micron::syscall(SYS_close, fd.fd));
  fd.reset();
  return r;
}

inline i32
shutdown(i32 fd, i32 how)
{
  return static_cast<i32>(micron::syscall(SYS_shutdown, fd, how));
}

inline i32
shutdown(fd_t fd, i32 how)
{
  return static_cast<i32>(micron::syscall(SYS_shutdown, fd.fd, how));
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// opens

inline auto
open(const char *name, i32 flags, u32 mode)
{
  if ( flags & __unsupported_open ) return -error::op_not_supported;
  return static_cast<i32>(micron::syscall(SYS_open, name, flags, mode));
}

inline auto
open(const char *name, i32 flags)
{
  return open(name, flags, 0);
}

inline fd_t
open_fd(const char *name, i32 flags, u32 mode = 0)
{
  return fd_t{ open(name, flags, mode) };
}

inline auto
openat(i32 dirfd, const char *pth, i32 flags, u32 mode)
{
  if ( flags & __unsupported_open ) return -error::op_not_supported;
  return static_cast<i32>(micron::syscall(SYS_openat, dirfd, pth, flags, mode));
}

inline fd_t
openat(fd_t dirfd, const char *pth, i32 flags, u32 mode = 0)
{
  return fd_t{ openat(dirfd.fd, pth, flags, mode) };
}

inline auto
creat(const char *pth, u32 mode)
{
  return static_cast<i32>(micron::syscall(SYS_open, pth, o_create | o_wronly | o_trunc, mode));
}

inline fd_t
creat_fd(const char *pth, u32 mode)
{
  return fd_t{ static_cast<i32>(micron::syscall(SYS_open, pth, o_create | o_wronly | o_trunc, mode)) };
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// syncs

inline i32
sync(void)
{
  return static_cast<i32>(micron::syscall(SYS_sync));
}

inline u32
umask(mode_t __mask)
{
  return static_cast<u32>(micron::syscall(SYS_umask, __mask));
}

inline i32
fsync(i32 fd)
{
  return static_cast<i32>(micron::syscall(SYS_fsync, fd));
}

inline i32
fsync(fd_t fd)
{
  return static_cast<i32>(micron::syscall(SYS_fsync, fd.fd));
}



inline i32
fdatasync(i32 fd)
{
  return static_cast<i32>(micron::syscall(SYS_fdatasync, fd));
}

inline i32
fdatasync(fd_t fd)
{
  return static_cast<i32>(micron::syscall(SYS_fdatasync, fd.fd));
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// truncs

// off64_t parameters: identical to off_t on 64-bit, but on 32-bit they carry a full
// 64-bit length via the *64 syscalls (the legacy SYS_truncate/SYS_ftruncate are 32-bit only).
inline auto
truncate(const char *path, posix::off64_t length)
{
  return static_cast<i32>(micron::syscall(SYS_truncate, path, 0, length));
}

inline auto
ftruncate(i32 fd, posix::off64_t length)
{
  return static_cast<i32>(micron::syscall(SYS_ftruncate, fd, 0, length));
}

inline auto
ftruncate(fd_t fd, posix::off64_t length)
{
  return ftruncate(fd.fd, length);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// dirs

inline max_t
getcwd(char *buf, usize size)
{
  const long r = micron::syscall(SYS___getcwd, buf, size);
  if ( r < 0 ) return r;
  usize n = 0;
  while ( n < size && buf[n] ) ++n;
  return static_cast<max_t>(n + 1);
}

inline i32
chdir(const char *path)
{
  return static_cast<i32>(micron::syscall(SYS_chdir, path));
}

inline i32
fchdir(i32 fd)
{
  return static_cast<i32>(micron::syscall(SYS_fchdir, fd));
}

inline i32
fchdir(fd_t fd)
{
  return static_cast<i32>(micron::syscall(SYS_fchdir, fd.fd));
}

inline i32
rmdir(const char *name)
{
  return static_cast<i32>(micron::syscall(SYS_rmdir, name));
}

inline auto
mkdir(const char *name, u32 mode)
{
  return static_cast<i32>(micron::syscall(SYS_mkdir, name, mode));
}

inline auto
mkdirat(i32 dirfd, const char *name, u32 mode)
{
  return static_cast<i32>(micron::syscall(SYS_mkdirat, dirfd, name, mode));
}

inline auto
mkdirat(fd_t dirfd, const char *name, u32 mode)
{
  return static_cast<i32>(micron::syscall(SYS_mkdirat, dirfd.fd, name, mode));
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// ch*s

inline auto
chroot(const char *path)
{
  return static_cast<i32>(micron::syscall(SYS_chroot, path));
}

inline i32
chmod(const char *name, u32 mode)
{
  return static_cast<i32>(micron::syscall(SYS_chmod, name, mode));
}

inline i32
fchmod(i32 fd, u32 mode)
{
  return static_cast<i32>(micron::syscall(SYS_fchmod, fd, mode));
}

inline i32
fchmod(fd_t fd, u32 mode)
{
  return static_cast<i32>(micron::syscall(SYS_fchmod, fd.fd, mode));
}

inline i32
fchmodat(i32 dirfd, const char *name, u32 mode, i32 flags)
{
  if ( flags & ~at_symlink_nofollow ) return -error::invalid_arg;
  return static_cast<i32>(micron::syscall(SYS_fchmodat, dirfd, name, mode, flags));
}

inline i32
fchmodat(fd_t dirfd, const char *name, u32 mode, i32 flags)
{
  return fchmodat(dirfd.fd, name, mode, flags);
}

inline auto
chown(const char *name, uid_t owner, gid_t group) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_chown, name, owner, group));
}

inline auto
fchown(i32 fd, uid_t owner, gid_t group) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_fchown, fd, owner, group));
}

inline auto
fchown(fd_t fd, uid_t owner, gid_t group) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_fchown, fd.fd, owner, group));
}

inline auto
lchown(const char *name, uid_t owner, gid_t group) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_lchown, name, owner, group));
}

inline auto
fchownat(i32 dirfd, const char *name, uid_t owner, gid_t group, i32 flags) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_fchownat, dirfd, name, owner, group, flags));
}

inline auto
fchownat(fd_t dirfd, const char *name, uid_t owner, gid_t group, i32 flags) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_fchownat, dirfd.fd, name, owner, group, flags));
}

inline auto
flock(i32 fd, i32 op) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_flock, fd, op));
}

inline auto
flock(fd_t fd, i32 op) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_flock, fd.fd, op));
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// seeks
inline posix::off64_t
lseek(i32 fd, posix::off64_t offset, i32 whence)
{
#if defined(__micron_arch_x86)
  return micron::__syscall_pair(SYS_lseek, fd, 0, offset, whence);
#else
  return micron::syscall(SYS_lseek, fd, 0, offset, whence);
#endif
}

inline posix::off64_t
lseek(fd_t fd, posix::off64_t offset, i32 whence)
{
  return lseek(fd.fd, offset, whence);
}

inline i32
fallocate(i32 fd, i32 mode, posix::off64_t offset, posix::off64_t len)
{
  if ( mode ) return -error::op_not_supported;
  const long r = micron::syscall(SYS_posix_fallocate, fd, 0, offset, len);
  return static_cast<i32>(r > 0 ? -r : r);
}

inline i32
fallocate(fd_t fd, i32 mode, posix::off64_t offset, posix::off64_t len)
{
  return fallocate(fd.fd, mode, offset, len);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// eventfd / close_range / openat2 / utimensat

constexpr i32 efd_semaphore = 2;
constexpr i32 efd_cloexec = o_cloexec;
constexpr i32 efd_nonblock = 4;

inline i32
eventfd(unsigned int initval, i32 flags)
{
  return static_cast<i32>(micron::syscall(SYS_eventfd, initval, flags));
}

constexpr unsigned int close_range_clofork = (1U << 3);
constexpr unsigned int close_range_cloexec = (1U << 2);

inline i32
close_range(unsigned int first, unsigned int last, unsigned int flags)
{
  if ( first > last ) return -error::invalid_arg;
  if ( flags & ~close_range_cloexec ) return -error::op_not_supported;
  if ( first > __INT_MAX__ ) return 0;
  if ( !flags && last >= __INT_MAX__ ) return static_cast<int>(micron::syscall(SYS_fcntl, first, 10, 0));
  const long max = micron::syscall(SYS_fcntl, 0, 11, 0);
  if ( max < 0 ) return static_cast<int>(max);
  for ( unsigned fd = first; fd <= last && fd <= static_cast<unsigned>(max); ++fd ) {
    if ( !flags ) micron::syscall(SYS_close, fd);
    else {
      const auto bits = micron::syscall(SYS_fcntl, fd, f_getfd, 0);
      if ( bits >= 0 ) micron::syscall(SYS_fcntl, fd, f_setfd, bits | fd_cloexec);
    }
  }
  return 0;
}

struct open_how {
  u64 flags;
  u64 mode;
  u64 resolve;
};

constexpr u64 resolve_no_xdev = 0x01;
constexpr u64 resolve_no_magiclinks = 0x02;
constexpr u64 resolve_no_symlinks = 0x04;
constexpr u64 resolve_beneath = 0x08;
constexpr u64 resolve_in_root = 0x10;
constexpr u64 resolve_cached = 0x20;

inline i32
openat2(i32 dirfd, const char *path, open_how &how)
{
  if ( how.resolve ) return -error::op_not_supported;
  if ( how.flags >> 32 || how.mode > 07777 ) return -error::invalid_arg;
  return openat(dirfd, path, static_cast<i32>(how.flags), static_cast<u32>(how.mode));
}

inline i32
utimensat(i32 dirfd, const char *path, const timespec_t *times, i32 flags)
{
  return static_cast<i32>(micron::syscall(SYS_utimensat, dirfd, path, times, flags));
}

inline i32
futimens(i32 fd, const timespec_t *times)
{
  return static_cast<i32>(micron::syscall(SYS_futimens, fd, times));
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// legacy file-time setters

struct utimbuf_t {
  time_t actime;
  time_t modtime;
};

inline i32
utime(const char *path, const utimbuf_t *times)
{
  if ( !times ) return utimensat(at_fdcwd, path, nullptr, 0);
  const timespec_t ts[2] = { { times->actime, 0 }, { times->modtime, 0 } };
  return utimensat(at_fdcwd, path, ts, 0);
}

inline i32
__utimes_at(i32 dirfd, const char *path, const timeval_t *times, i32 flags)
{
  if ( !times ) return utimensat(dirfd, path, nullptr, flags);
  if ( static_cast<u64>(times[0].tv_usec) >= 1'000'000 || static_cast<u64>(times[1].tv_usec) >= 1'000'000 ) return -error::invalid_arg;
  const timespec_t ts[2] = { { times[0].tv_sec, static_cast<decltype(timespec_t{}.tv_nsec)>(times[0].tv_usec) * 1'000 },
                             { times[1].tv_sec, static_cast<decltype(timespec_t{}.tv_nsec)>(times[1].tv_usec) * 1'000 } };
  return utimensat(dirfd, path, ts, flags);
}

inline i32
utimes(const char *path, const timeval_t times[2])
{
  return __utimes_at(at_fdcwd, path, times, 0);
}

inline i32
futimesat(i32 dirfd, const char *path, const timeval_t times[2])
{
  return __utimes_at(dirfd, path, times, 0);
}

inline i32
lutimes(const char *path, const timeval_t times[2])
{
  return __utimes_at(at_fdcwd, path, times, at_symlink_nofollow);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// renames

inline i32
rename(const char *__restrict oldpath, const char *__restrict newpath)
{
  return static_cast<i32>(micron::syscall(SYS_rename, oldpath, newpath));
}

inline i32
renameat(i32 oldfd, const char *__restrict oldpath, i32 newfd, const char *__restrict newpath)
{
  return static_cast<i32>(micron::syscall(SYS_renameat, oldfd, oldpath, newfd, newpath));
}

inline i32
renameat(fd_t oldfd, const char *__restrict oldpath, fd_t newfd, const char *__restrict newpath)
{
  return static_cast<i32>(micron::syscall(SYS_renameat, oldfd.fd, oldpath, newfd.fd, newpath));
}

inline i32
renameat2(i32 oldfd, const char *__restrict oldpath, i32 newfd, const char *__restrict newpath, i32 flags)
{
  return flags ? -error::op_not_supported : renameat(oldfd, oldpath, newfd, newpath);
}

inline i32
renameat2(fd_t oldfd, const char *__restrict oldpath, fd_t newfd, const char *__restrict newpath, i32 flags)
{
  return flags ? -error::op_not_supported : renameat(oldfd.fd, oldpath, newfd.fd, newpath);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// links

inline auto
link(const char *oldpath, const char *newpath)
{
  return static_cast<i32>(micron::syscall(SYS_link, oldpath, newpath));
}

inline auto
linkat(i32 olddirfd, const char *oldpath, i32 newdirfd, const char *newpath, i32 flags)
{
  return static_cast<i32>(micron::syscall(SYS_linkat, olddirfd, oldpath, newdirfd, newpath, flags));
}

inline auto
linkat(fd_t olddirfd, const char *oldpath, fd_t newdirfd, const char *newpath, i32 flags)
{
  return static_cast<i32>(micron::syscall(SYS_linkat, olddirfd.fd, oldpath, newdirfd.fd, newpath, flags));
}

inline auto
symlink(const char *target, const char *linkpath)
{
  return static_cast<i32>(micron::syscall(SYS_symlink, target, linkpath));
}

inline auto
symlinkat(const char *target, i32 newdirfd, const char *linkpath)
{
  return static_cast<i32>(micron::syscall(SYS_symlinkat, target, newdirfd, linkpath));
}

inline auto
symlinkat(const char *target, fd_t newdirfd, const char *linkpath)
{
  return static_cast<i32>(micron::syscall(SYS_symlinkat, target, newdirfd.fd, linkpath));
}

// max_t == long int
inline max_t
readlink(const char *path, char *buf, usize bufsiz)
{
  return micron::syscall(SYS_readlink, path, buf, bufsiz);
}

inline max_t
readlinkat(i32 dirfd, const char *path, char *buf, usize bufsiz)
{
  return micron::syscall(SYS_readlinkat, dirfd, path, buf, bufsiz);
}

inline max_t
readlinkat(fd_t dirfd, const char *path, char *buf, usize bufsiz)
{
  return micron::syscall(SYS_readlinkat, dirfd.fd, path, buf, bufsiz);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// unlinks

inline i32
unlink(const char *path)
{
  return static_cast<i32>(micron::syscall(SYS_unlink, path));
}

inline i32
unlinkat(i32 dirfd, const char *path, i32 flags)
{
  return static_cast<i32>(micron::syscall(SYS_unlinkat, dirfd, path, flags));
}

inline i32
unlinkat(fd_t dirfd, const char *path, i32 flags)
{
  return static_cast<i32>(micron::syscall(SYS_unlinkat, dirfd.fd, path, flags));
}

inline i32
access(const char *path, i32 mode)
{
  return static_cast<i32>(micron::syscall(SYS_access, path, mode));
}

inline i32
faccessat(i32 dirfd, const char *name, i32 mode, i32 flags)
{
  return static_cast<i32>(micron::syscall(SYS_faccessat, dirfd, name, mode, flags));
}

inline i32
faccessat(fd_t dirfd, const char *name, i32 mode, i32 flags)
{
  return faccessat(dirfd.fd, name, mode, flags);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// ents

inline max_t
getdents(i32 dirfd, __bsd_dirent &dirp, u32 count)
{
  return (micron::syscall(SYS___getdents30, dirfd, &dirp, count));
}

inline max_t
getdents64(i32 dirfd, __bsd_dirent64 &dirp, u32 count)
{
  return (micron::syscall(SYS___getdents30, dirfd, &dirp, count));
}

inline max_t
getdents64(i32 dirfd, void *dirp, u32 count)
{
  return (micron::syscall(SYS___getdents30, dirfd, dirp, count));
}

inline max_t
getdents64(fd_t dirfd, void *dirp, u32 count)
{
  return (micron::syscall(SYS___getdents30, dirfd.fd, dirp, count));
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// mks

inline i32
mkfifo(const char *path, posix::mode_t mode)
{
  return static_cast<i32>(micron::syscall(SYS_mkfifo, path, mode));
}

inline i32
mknod(const char *path, posix::mode_t mode, posix::dev_t dev)
{
  return static_cast<i32>(micron::syscall(SYS_mknodat, at_fdcwd, path, mode, 0, dev));
}

inline i32
mknodat(i32 dirfd, const char *path, posix::mode_t mode, posix::dev_t dev)
{
  return static_cast<i32>(micron::syscall(SYS_mknodat, dirfd, path, mode, 0, dev));
}

inline i32
mknodat(fd_t dirfd, const char *path, posix::mode_t mode, posix::dev_t dev)
{
  return mknodat(dirfd.fd, path, mode, dev);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// sendfile + splices

inline max_t
sendfile(i32 out_fd, i32 in_fd, posix::off64_t *offset, usize count)
{
  if ( !count ) return 0;
  const auto pos = offset ? *offset : lseek(in_fd, 0, seek_cur);
  if ( pos < 0 ) return offset ? -error::invalid_arg : pos;
  byte buf[16384];
  const long n = micron::syscall(SYS_pread, in_fd, buf, count < sizeof(buf) ? count : sizeof(buf), 0, pos);
  if ( n <= 0 ) return n;
  const long wrote = micron::syscall(SYS_write, out_fd, buf, n);
  if ( wrote > 0 ) {
    if ( offset ) *offset += wrote;
    else lseek(in_fd, wrote, seek_cur);
  }
  return wrote;
}

inline max_t
sendfile(fd_t out_fd, fd_t in_fd, posix::off64_t *offset, usize count)
{
  return sendfile(out_fd.fd, in_fd.fd, offset, count);
}

inline max_t
copy_file_range(i32 fd_in, posix::off64_t *off_in, i32 fd_out, posix::off64_t *off_out, usize len, u32 flags)
{
  if ( flags ) return -error::invalid_arg;
  if ( !len ) return 0;
  if ( !off_out ) return sendfile(fd_out, fd_in, off_in, len);
  const auto pos = off_in ? *off_in : lseek(fd_in, 0, seek_cur);
  if ( pos < 0 || *off_out < 0 ) return -error::invalid_arg;
  byte buf[16384];
  const long n = micron::syscall(SYS_pread, fd_in, buf, len < sizeof(buf) ? len : sizeof(buf), 0, pos);
  if ( n <= 0 ) return n;
  const long wrote = micron::syscall(SYS_pwrite, fd_out, buf, n, 0, *off_out);
  if ( wrote > 0 ) {
    if ( off_in ) *off_in += wrote;
    else lseek(fd_in, wrote, seek_cur);
    *off_out += wrote;
  }
  return wrote;
}

inline max_t
copy_file_range(fd_t fd_in, posix::off64_t *off_in, fd_t fd_out, posix::off64_t *off_out, usize len, u32 flags)
{
  return copy_file_range(fd_in.fd, off_in, fd_out.fd, off_out, len, flags);
}

inline fd_t
inotify_init1(i32)
{
  return fd_t{ -error::op_not_supported };
}

inline fd_t
inotify_init()
{
  return inotify_init1(0);
}

inline i32
inotify_add_watch(fd_t, const char *, u32)
{
  return -error::op_not_supported;
}

inline i32
inotify_rm_watch(fd_t, i32)
{
  return -error::op_not_supported;
}

// inotify event masks
constexpr u32 in_access = 0x00000001;
constexpr u32 in_modify = 0x00000002;
constexpr u32 in_attrib = 0x00000004;
constexpr u32 in_close_write = 0x00000008;
constexpr u32 in_close_nowrite = 0x00000010;
constexpr u32 in_close = in_close_write | in_close_nowrite;
constexpr u32 in_open = 0x00000020;
constexpr u32 in_moved_from = 0x00000040;
constexpr u32 in_moved_to = 0x00000080;
constexpr u32 in_move = in_moved_from | in_moved_to;
constexpr u32 in_create = 0x00000100;
constexpr u32 in_delete = 0x00000200;
constexpr u32 in_delete_self = 0x00000400;
constexpr u32 in_move_self = 0x00000800;
constexpr u32 in_all_events = 0x00000FFF;
constexpr u32 in_nonblock = 4;
constexpr u32 in_cloexec = 0x100000;

__micron_diagnostic_push
__micron_diagnostic_ignored("-Wpedantic")
    // TODO: fix ISO c++ pedantry
    struct inotify_event_t {
  i32 wd;
  u32 mask;
  u32 cookie;
  u32 len;
  char name[];
};

__micron_diagnostic_pop

// extattr uses separate user and system namespaces.
inline int
__attr_space(const char *&name)
{
  if ( !name ) return 0;
  auto prefix = [&](const char *p) {
    usize n = 0;
    while ( p[n] && name[n] == p[n] ) ++n;
    if ( p[n] ) return false;
    name += n;
    return true;
  };
  if ( prefix("user.") ) return 1;
  if ( prefix("system.") ) return 2;
  return 0;
}

template<class T>
inline max_t
__attr_list(long nr, T target, char *out, usize size)
{
  // each attribute name starts with its length in bytes
  max_t total = 0;
  for ( int ns = 1; ns <= 2; ++ns ) {
    const auto needed = micron::syscall(nr, target, ns, nullptr, 0);
    if ( ns == 2 && (needed == -error::permissions || needed == -error::permission_denied) ) continue;
    if ( needed < 0 ) return needed;
    if ( !needed ) continue;
    if ( needed > 65536 ) return -error::arguments_too_big;
    char *tmp = reinterpret_cast<char *>(micron::syscall(SYS_mmap, nullptr, needed, 3, 0x1002, -1, 0, 0LL));
    if ( micron::syscall_failed(reinterpret_cast<long>(tmp)) ) return reinterpret_cast<long>(tmp);
    const long n = micron::syscall(nr, target, ns, tmp, needed);
    const char *prefix = ns == 1 ? "user." : "system.";
    if ( n < 0 ) total = n;
    for ( long i = 0; i < n; ) {
      const auto len = static_cast<u8>(tmp[i++]);
      if ( len > n - i ) { total = -error::not_representable; break; }
      const max_t end = total + (ns == 1 ? 5 : 7) + len + 1;
      if ( size && static_cast<usize>(end) > size ) { total = -error::not_representable; break; }
      if ( size ) {
        for ( auto p = prefix; *p; ++p ) out[total++] = *p;
        for ( int j = 0; j < len; ++j ) out[total++] = tmp[i+j];
        out[total] = 0;
      }
      total = end;
      i += len;
    }
    micron::syscall(SYS_munmap, tmp, needed);
    if ( total < 0 ) return total;
  }
  return total;
}

inline max_t
    getxattr(const char *path, const char *name, void *value, usize size)
{
  const int ns = __attr_space(name);
  if ( !ns ) return -error::op_not_supported;
  return micron::syscall(SYS_extattr_get_file, path, ns, name, value, size);
}

inline max_t
lgetxattr(const char *path, const char *name, void *value, usize size)
{
  const int ns = __attr_space(name);
  if ( !ns ) return -error::op_not_supported;
  return micron::syscall(SYS_extattr_get_link, path, ns, name, value, size);
}

inline max_t
fgetxattr(i32 fd, const char *name, void *value, usize size)
{
  const int ns = __attr_space(name);
  if ( !ns ) return -error::op_not_supported;
  return micron::syscall(SYS_extattr_get_fd, fd, ns, name, value, size);
}

inline max_t
fgetxattr(fd_t fd, const char *name, void *value, usize size)
{
  const int ns = __attr_space(name);
  if ( !ns ) return -error::op_not_supported;
  return micron::syscall(SYS_extattr_get_fd, fd.fd, ns, name, value, size);
}

inline i32
setxattr(const char *path, const char *name, const void *value, usize size, i32 flags)
{
  const int ns = __attr_space(name);
  if ( !ns ) return -error::op_not_supported;
  if ( flags ) return -error::op_not_supported;
  const long r = micron::syscall(SYS_extattr_set_file, path, ns, name, value, size);
  return r < 0 ? static_cast<i32>(r) : 0;
}

inline i32
lsetxattr(const char *path, const char *name, const void *value, usize size, i32 flags)
{
  const int ns = __attr_space(name);
  if ( !ns ) return -error::op_not_supported;
  if ( flags ) return -error::op_not_supported;
  const long r = micron::syscall(SYS_extattr_set_link, path, ns, name, value, size);
  return r < 0 ? static_cast<i32>(r) : 0;
}

inline i32
fsetxattr(i32 fd, const char *name, const void *value, usize size, i32 flags)
{
  const int ns = __attr_space(name);
  if ( !ns ) return -error::op_not_supported;
  if ( flags ) return -error::op_not_supported;
  const long r = micron::syscall(SYS_extattr_set_fd, fd, ns, name, value, size);
  return r < 0 ? static_cast<i32>(r) : 0;
}

inline i32
fsetxattr(fd_t fd, const char *name, const void *value, usize size, i32 flags)
{
  const int ns = __attr_space(name);
  if ( !ns ) return -error::op_not_supported;
  if ( flags ) return -error::op_not_supported;
  const long r = micron::syscall(SYS_extattr_set_fd, fd.fd, ns, name, value, size);
  return r < 0 ? static_cast<i32>(r) : 0;
}

inline max_t
listxattr(const char *path, char *list, usize size)
{
  return __attr_list(SYS_extattr_list_file, path, list, size);
}

inline max_t
llistxattr(const char *path, char *list, usize size)
{
  return __attr_list(SYS_extattr_list_link, path, list, size);
}

inline max_t
flistxattr(fd_t fd, char *list, usize size)
{
  return __attr_list(SYS_extattr_list_fd, fd.fd, list, size);
}

inline i32
removexattr(const char *path, const char *name)
{
  const int ns = __attr_space(name);
  if ( !ns ) return -error::op_not_supported;
  return static_cast<i32>(micron::syscall(SYS_extattr_delete_file, path, ns, name));
}

inline i32
fremovexattr(fd_t fd, const char *name)
{
  const int ns = __attr_space(name);
  if ( !ns ) return -error::op_not_supported;
  return static_cast<i32>(micron::syscall(SYS_extattr_delete_fd, fd.fd, ns, name));
}

inline int
__anonymous_file(int dirfd)
{
  char name[] = ".micron-0000000000000000";
  u64 random;
  for ( int i = 0; i < 16; ++i ) {
    if ( micron::syscall(SYS_getrandom, &random, sizeof(random), 0) != sizeof(random) ) return -error::io_error;
    for ( int j = 0; j < 16; ++j ) name[8+j] = "0123456789abcdef"[(random >> (j*4)) & 15];
    const int fd = posix::openat(dirfd, name, posix::o_create | posix::o_excl | posix::o_rdwr | posix::o_cloexec, 0600);
    if ( fd == -error::file_exists ) continue;
    if ( fd < 0 ) return fd;
    const int r = posix::unlinkat(dirfd, name, 0);
    if ( !r ) return fd;
    posix::close(fd);
    return r;
  }
  return -error::file_exists;
}
};      // namespace posix
};      // namespace micron
