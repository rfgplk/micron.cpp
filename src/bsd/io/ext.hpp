//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../memory/addr.hpp"
#include "../../string/sstring.hpp"
#include "../../syscall.hpp"
#include "../../types.hpp"
#include "../sys/fcntl.hpp"
#include "../sys/stat.hpp"
#include "../sys/types.hpp"

#include "inode.hpp"
#include "io_structs.hpp"

#include "sys.hpp"

namespace micron
{
namespace posix
{

struct auto_fd {
  fd_t fd;

  auto_fd() : fd(invalid_fd) { }

  explicit auto_fd(fd_t f) : fd(f) { }

  explicit auto_fd(i32 raw) : fd(raw) { }

  auto_fd(const auto_fd &) = delete;
  auto_fd &operator=(const auto_fd &) = delete;

  auto_fd(auto_fd &&o) noexcept : fd(o.fd) { o.fd.reset(); }

  auto_fd &
  operator=(auto_fd &&o) noexcept
  {
    if ( this == &o ) return *this;
    if ( fd.open() ) posix::close(fd.fd);
    fd = o.fd;
    o.fd.reset();
    return *this;
  }

  ~auto_fd()
  {
    if ( fd.open() ) posix::close(fd.fd);
  }

  bool
  valid() const
  {
    return fd.open();
  }

  explicit
  operator bool() const
  {
    return valid();
  }

  explicit
  operator i32() const
  {
    return fd.fd;
  }

  i32
  raw() const
  {
    return fd.fd;
  }

  fd_t
  release()
  {
    fd_t tmp = fd;
    fd.reset();
    return tmp;
  }
};

inline fd_t
open_read(const char *path)
{
  return fd_t{ (posix::openat(at_fdcwd, path, o_rdonly | o_cloexec, 0)) };
}

inline fd_t
open_write(const char *path, u32 mode = mode_file)
{
  return fd_t{ (posix::openat(at_fdcwd, path, o_wronly | o_create | o_trunc | o_cloexec, mode)) };
}

inline fd_t
open_append(const char *path, u32 mode = mode_file)
{
  return fd_t{ (posix::openat(at_fdcwd, path, o_wronly | o_create | o_append | o_cloexec, mode)) };
}

inline fd_t
open_rdwr(const char *path, u32 mode = mode_file)
{
  return fd_t{ (posix::openat(at_fdcwd, path, o_rdwr | o_create | o_cloexec, mode)) };
}

inline fd_t
open_excl(const char *path, u32 mode = mode_file)
{
  return fd_t{ (posix::openat(at_fdcwd, path, o_rdwr | o_create | o_excl | o_cloexec, mode)) };
}

inline fd_t
open_flags(const char *path, i32 flags, u32 mode = 0)
{
  return fd_t{ (posix::openat(at_fdcwd, path, flags, mode)) };
}

inline fd_t
open_at(fd_t dirfd, const char *path, i32 flags, u32 mode = 0)
{
  return fd_t{ (posix::openat(dirfd.fd, path, flags, mode)) };
}

inline fd_t
create_file(const char *path, u32 mode = mode_file)
{
  return fd_t{ (posix::creat(path, mode)) };
}

inline auto_fd
open_read_s(const char *path)
{
  return auto_fd{ open_read(path) };
}

inline auto_fd
open_write_s(const char *path, u32 mode = mode_file)
{
  return auto_fd{ open_write(path, mode) };
}

inline auto_fd
open_append_s(const char *path, u32 mode = mode_file)
{
  return auto_fd{ open_append(path, mode) };
}

inline auto_fd
open_rdwr_s(const char *path, u32 mode = mode_file)
{
  return auto_fd{ open_rdwr(path, mode) };
}

inline i32
close_fd(fd_t &fd)
{
  i32 r = -1;
  if ( fd.open() ) {
    r = (posix::close(fd.fd));
    fd.reset();
  }
  return r;
}

inline dir_t
opendir(const char *path)
{
  return dir_t{ (posix::openat(at_fdcwd, path, o_rdonly | o_directory | o_cloexec, 0)) };
}

inline dir_t
opendir_at(fd_t parent, const char *name)
{
  return dir_t{ (posix::openat(parent.fd, name, o_rdonly | o_directory | o_cloexec, 0)) };
}

inline i32
closedir(fd_t &ds)
{
  return close_fd(ds);
}

inline __impl_dir
__dir_entry(const fd_t &fd, const __bsd_dirent64 &entry)
{
  u8 type = entry.d_type;
  if ( type == dt_unknown ) {
    // optical filesystems may omit the type; preserve links when resolving it
    stat_t st{};
    if ( fstatat(fd, entry.d_name, st, at_symlink_nofollow) == 0 ) type = static_cast<u8>((st.st_mode & __format_mask) >> 12);
  }
  return { entry.d_name, type, entry.d_ino };
}

inline __impl_dir
readdir(const fd_t &_f)
{
  // grow by one alignment unit so we never consume a second record
  // a short buffer can return zero even before the end of the directory
  constexpr usize max_record = (__builtin_offsetof(__bsd_dirent64, d_name) + name_max + 1 + 7) & ~usize(7);
  alignas(__bsd_dirent64) char buf[max_record];
  for ( usize size = 16; size <= max_record; size += 8 ) {
    max_t nr;
    do {
      nr = posix::getdents64(_f.fd, buf, static_cast<u32>(size));
    } while ( nr == -error::interrupted );
    if ( !nr || nr == -error::invalid_arg ) continue;
    if ( nr <= 0 || static_cast<usize>(nr) > size ) break;
    const __bsd_dirent64 *p = nullptr;
    if ( !__dirent64_validate(buf, 0, static_cast<usize>(nr), p) ) break;
    return __dir_entry(_f, *p);
  }
  return { "", dt_end, 0 };
}

struct readdir_ctx {
  alignas(__bsd_dirent64) char buf[8192];
  usize bufpos = 0;
  usize nread = 0;
};

inline __impl_dir
readdir_r(const fd_t &_f, readdir_ctx &ctx)
{
  if ( ctx.nread > sizeof(ctx.buf) ) return { "", dt_end, 0 };
  if ( ctx.bufpos >= ctx.nread ) {
    max_t __nr;
    do {
      __nr = posix::getdents64(_f.fd, ctx.buf, sizeof(ctx.buf));
    } while ( __nr == -error::interrupted );
    ctx.bufpos = 0;
    if ( __nr <= 0 ) {
      ctx.nread = 0;
      return { "", dt_end, 0 };
    }
    ctx.nread = static_cast<usize>(__nr);
  }

  const __bsd_dirent64 *p = nullptr;
  const u16 reclen = __dirent64_validate(ctx.buf, ctx.bufpos, ctx.nread, p);
  if ( reclen == 0 ) {      // malformed/hostile record: stop iterating
    ctx.bufpos = ctx.nread;
    return { "", dt_end, 0 };
  }
  ctx.bufpos += reclen;
  return __dir_entry(_f, *p);
}

inline i32
mkdir_d(const char *path)
{
  return (posix::mkdir(path, mode_dir));
}

inline i32
mkdir_at(fd_t dirfd, const char *name, u32 mode = mode_dir)
{
  return (posix::mkdirat(dirfd.fd, name, mode));
}

// mkdir -p equiv, make all parents
inline i32
mkdir_p(const char *path, u32 mode = mode_dir)
{
  if ( !path ) return -error::bad_address;
  if ( !*path ) return -error::no_entry;
  char buf[path_max];
  usize i = 0;
  while ( i < path_max - 1 && path[i] ) {
    buf[i] = path[i];
    ++i;
  }
  if ( path[i] ) return -error::name_too_long;
  buf[i] = '\0';

  for ( usize j = 1; j <= i; ++j ) {
    if ( buf[j] == '/' || buf[j] == '\0' ) {
      char saved = buf[j];
      buf[j] = '\0';
      i32 r = posix::mkdir(buf, mode);
      if ( r == -error::file_exists ) {
        stat_t st{};
        if ( i32 err = posix::stat(buf, st) ) return err;
        if ( !__impl::stat_is_dir(st) ) return j == i ? r : -error::not_a_dir;
      } else if ( r < 0 ) {
        return r;
      }
      buf[j] = saved;
    }
  }
  return 0;
}

inline i32
remove(const char *path)
{
  i32 r = posix::unlink(path);
  if ( r == -error::is_a_dir ) r = posix::rmdir(path);
  return r;
}

inline bool
path_exists(const char *path)
{
  return posix::access(path, f_ok) == 0;
}

template<typename T>
  requires(!micron::is_pointer_v<T>)
inline max_t
write_all(fd_t fd, const T &buf, usize len)
{
  usize written = 0;
  const byte *p = real_addr_as<const byte>(buf);
  while ( written < len ) {
    max_t r = posix::write(fd.fd, p + written, len - written);
    if ( r < 0 ) {
      if ( r == -error::interrupted ) continue;      // retry on EINTR rather than truncating
      return r;
    }
    if ( r == 0 ) break;
    written += static_cast<usize>(r);
  }
  return static_cast<max_t>(written);
}

template<typename T>
inline max_t
write_all(fd_t fd, const T *buf, usize len)
{
  usize written = 0;
  const byte *p = reinterpret_cast<const byte *>(buf);
  while ( written < len ) {
    max_t r = posix::write(fd.fd, p + written, len - written);
    if ( r < 0 ) {
      if ( r == -error::interrupted ) continue;      // retry on EINTR rather than truncating
      return r;
    }
    if ( r == 0 ) break;
    written += static_cast<usize>(r);
  }
  return static_cast<max_t>(written);
}

template<typename T>
inline max_t
read_all(fd_t fd, T *buf, usize len)
{
  usize got = 0;
  byte *p = reinterpret_cast<byte *>(buf);
  while ( got < len ) {
    max_t r = posix::read(fd.fd, p + got, len - got);
    if ( r < 0 ) {
      if ( r == -error::interrupted ) continue;      // retry on EINTR rather than truncating
      return r;
    }
    if ( r == 0 ) break;      // EOF
    got += static_cast<usize>(r);
  }
  return static_cast<max_t>(got);
}

inline posix::off64_t
seek_to(fd_t fd, posix::off64_t offset)
{
  return (posix::lseek(fd.fd, offset, seek_set));
}

inline posix::off64_t
seek_by(fd_t fd, posix::off64_t delta)
{
  return (posix::lseek(fd.fd, delta, seek_cur));
}

inline posix::off64_t
tell(fd_t fd)
{
  return (posix::lseek(fd.fd, 0, seek_cur));
}

inline i32
truncate(fd_t fd, posix::off64_t length)
{
  return (posix::ftruncate(fd.fd, length));
}

inline i32
clear_file(fd_t fd)
{
  return truncate(fd, 0);
}

inline i32
flush(fd_t fd)
{
  return (posix::fsync(fd.fd));
}

inline i32
flush_data(fd_t fd)
{
  return (posix::fdatasync(fd.fd));
}

inline max_t
copy_fd(fd_t out_fd, fd_t in_fd, usize count)
{
  usize done = 0;
  while ( done < count ) {
    max_t r = posix::copy_file_range(in_fd.fd, nullptr, out_fd.fd, nullptr, count - done, 0);
    if ( r < 0 ) {
      if ( r == -error::interrupted ) continue;      // retry on EINTR
      return r;
    }
    if ( r == 0 ) break;      // source exhausted
    done += static_cast<usize>(r);
  }
  return static_cast<max_t>(done);
}

inline i32
copy_file(const char *src, const char *dst, u32 mode = mode_file)
{
  auto_fd in{ open_flags(src, o_rdonly | o_cloexec | o_largefile) };
  if ( !in ) return in.raw();
  stat_t from{}, to{};
  if ( i32 err = posix::fstat(in.fd, from) ) return err;
  if ( __impl::stat_is_dir(from) ) return -error::is_a_dir;
  if ( from.st_size < 0 ) return -error::overflow;

  // Check open file identities before truncating a possible hard link.
  auto_fd out{ open_flags(dst, o_wronly | o_create | o_cloexec | o_largefile, mode) };
  if ( !out ) return out.raw();
  if ( i32 err = posix::fstat(out.fd, to) ) return err;
  if ( is_same_file(from, to) ) return -error::invalid_arg;
  if ( __impl::stat_is_reg(to) ) {
    if ( i32 err = clear_file(out.fd) ) return err;
  }
  for ( posix::off64_t left = from.st_size; left > 0; ) {
    const usize chunk = left > 0x7ffff000 ? 0x7ffff000 : static_cast<usize>(left);
    const max_t sent = copy_fd(out.fd, in.fd, chunk);
    if ( sent < 0 ) return static_cast<i32>(sent);
    if ( static_cast<usize>(sent) != chunk ) return -error::io_error;
    left -= sent;
  }
  return close_fd(out.fd);
}

struct dir_handle {
  dir_t fd;
  readdir_ctx ctx{};

  dir_handle() : fd(invalid_fd) { }

  explicit dir_handle(const char *path) : fd(opendir(path)) { }

  explicit dir_handle(dir_t d) : fd(d) { }

  dir_handle(const dir_handle &) = delete;
  dir_handle &operator=(const dir_handle &) = delete;

  dir_handle(dir_handle &&o) noexcept : fd(o.fd), ctx(o.ctx) { o.fd.reset(); }

  ~dir_handle()
  {
    if ( fd.open() ) close_fd(fd);
  }

  bool
  valid() const
  {
    return fd.open();
  }

  explicit
  operator bool() const
  {
    return valid();
  }

  __impl_dir
  next()
  {
    if ( !valid() ) return { "", dt_end, 0 };
    return readdir_r(fd, ctx);
  }

  void
  rewind()
  {
    if ( posix::lseek(fd.fd, 0, seek_set) == 0 ) ctx.bufpos = ctx.nread = 0;
  }
};

template<typename Fn>
inline void
for_each_entry(const char *path, Fn &&fn)
{
  dir_handle dh(path);
  if ( !dh ) return;

  readdir_ctx ctx{};
  for ( ;; ) {
    __impl_dir e = readdir_r(dh.fd, ctx);
    if ( e.at_end() ) break;
    // Skip self and parent entries
    if ( e.d_name[0] == '.' && (e.d_name[1] == '\0' || (e.d_name[1] == '.' && e.d_name[2] == '\0')) ) continue;
    fn(e);
  }
}

};      // namespace posix

};      // namespace micron
