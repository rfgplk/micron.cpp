//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "iosys.hpp"

#include "../../concepts.hpp"
#include "../../except.hpp"
#include "../../string/strings.hpp"

#include "../../linux/io/inode.hpp"
#include "../../linux/sys/fcntl.hpp"
#include "../../linux/sys/ioctl.hpp"
#include "../../linux/sys/limits.hpp"
#include "../../memory/mman.hpp"
#include "../../memory/mmap_bits.hpp"
#include "../bits.hpp"

#include "../../linux/io.hpp"
#include "os_file.hpp"

namespace micron
{
namespace io
{

inline constexpr u32 f_seal_seal = 0x0001;
inline constexpr u32 f_seal_shrink = 0x0002;
inline constexpr u32 f_seal_grow = 0x0004;
inline constexpr u32 f_seal_write = 0x0008;
inline constexpr u32 f_add_seals = 1033;
inline constexpr u32 f_get_seals = 1034;

class volatile_t
{
  inline bool
  __alive(void) const
  {
    if ( __handle.invalid() ) [[unlikely]] {
      exc<except::io_error>("micron::volatile_t, fd isn't open.");
      return false;
    }
    return true;
  }

  inline void
  __create(const char *name, unsigned int flags)
  {
    __handle.fd = micron::memfd_create(name, flags);
    if ( __handle.has_error() ) exc<except::io_error>("micron::volatile_t, memfd_create failed.");
    micron::zero(&sd);
  }

  max_t
  __wrote(max_t n)
  {
    if ( n > 0 ) micron::zero(&sd);
    return n;
  }

  inline void
  __clone_fd(i32 src_fd)
  {
    stat_t src{}, dst{};
    if ( i32 e = posix::fstat(src_fd, src); e < 0 ) exc_e<except::io_error>(e, "micron::volatile_t, cannot stat source.");
    if ( i32 e = posix::fstat(__handle, dst); e < 0 ) exc_e<except::io_error>(e, "micron::volatile_t, cannot stat destination.");
    if ( posix::is_same_file(src, dst) ) return;
    if ( posix::__impl::stat_is_dir(src) ) exc_e<except::io_error>(-error::is_a_dir, "micron::volatile_t, cannot clone directory.");

    // Keep the source position for seekable files, including zero-sized procfs files.
    // Avoid pre-sizing the destination, which would mask short copies with zeroes.
    posix::off64_t src_off = 0, dst_off = 0;
    bool use_range = posix::__impl::stat_is_reg(src) && src.st_size > 0;
    bool positional = posix::__impl::stat_is_reg(src);
    byte buf[16384];
    for ( ;; ) {
      if ( use_range && src_off < src.st_size ) {
        const auto remaining = src.st_size - src_off;
        const usize want = remaining > (1 << 20) ? (1 << 20) : static_cast<usize>(remaining);
        const max_t n = posix::copy_file_range(src_fd, &src_off, __handle.fd, &dst_off, want, 0u);
        if ( n > 0 || n == -error::interrupted ) continue;
        if ( n < 0 && n != -error::cross_device_link && n != -error::bad_syscall && n != -error::invalid_arg
             && n != -error::op_not_supported ) exc_e<except::io_error>(static_cast<i32>(n), "micron::volatile_t, copy failed.");
        use_range = false;
      }
      if ( src.st_size > 0 && src_off >= src.st_size ) break;
      const max_t n = positional ? posix::pread(src_fd, buf, sizeof(buf), src_off) : posix::read(src_fd, buf, sizeof(buf));
      if ( n == -error::interrupted ) continue;
      if ( n < 0 ) exc_e<except::io_error>(static_cast<i32>(n), "micron::volatile_t, read failed.");
      if ( n == 0 ) break;
      usize done = 0;
      while ( done < static_cast<usize>(n) ) {
        const max_t w = posix::pwrite(__handle.fd, buf + done, static_cast<usize>(n) - done, dst_off);
        if ( w == -error::interrupted ) continue;
        if ( w <= 0 ) exc_e<except::io_error>(w ? static_cast<i32>(w) : -error::io_error, "micron::volatile_t, write failed.");
        done += static_cast<usize>(w);
        dst_off += w;
      }
      src_off += n;
    }
    if ( dst.st_size > dst_off ) {
      if ( i32 e = truncate(dst_off); e < 0 ) exc_e<except::io_error>(e, "micron::volatile_t, truncate failed.");
    }
    micron::zero(&sd);
    rewind();
  }

public:
  micron::sstr<max_name> fname;
  fd_t __handle;
  mutable stat_t sd;
  mutable void *__map_addr = nullptr;
  mutable usize __map_len = 0;

  ~volatile_t() { close(); }

  volatile_t() : fname(), __handle(-1), sd() { __create("micron_volatile", mfd_cloexec); }

  explicit volatile_t(const char *name, unsigned int flags = mfd_cloexec) : fname(name), __handle(-1), sd() { __create(name, flags); }

  template<is_string T> explicit volatile_t(const T &name, unsigned int flags = mfd_cloexec) : volatile_t(name.c_str(), flags) { }

  explicit volatile_t(const char *name, usize initial_size, unsigned int flags) : volatile_t(name, flags)
  {
#if defined(__micron_arch_width_64)
    if ( initial_size > __INT64_MAX__ ) exc_e<except::io_error>(-error::overflow, "micron::volatile_t, size overflow.");
#endif
    if ( i32 e = truncate(static_cast<posix::off64_t>(initial_size)); e < 0 ) exc_e<except::io_error>(e, "micron::volatile_t, truncate failed.");
  }

  volatile_t(const volatile_t &o) : volatile_t(o.fname.c_str(), mfd_cloexec)
  {
    if ( o.valid() ) __clone_fd(o.raw_fd());
  }

  volatile_t(volatile_t &&o) noexcept
      : fname(micron::move(o.fname)), __handle(o.__handle), sd(o.sd), __map_addr(o.__map_addr), __map_len(o.__map_len)
  {
    o.__handle = posix::invalid_fd;
    micron::zero(&o.sd);
    o.__map_addr = nullptr;      // transfer the mapping; the moved-from object must not munmap it
    o.__map_len = 0;
  }

  volatile_t &
  operator=(volatile_t &&o) noexcept
  {
    if ( this == &o ) return *this;
    close();      // munmaps this object's own live mapping (if any) before taking o's
    fname = micron::move(o.fname);
    __handle = o.__handle;
    sd = o.sd;
    __map_addr = o.__map_addr;
    __map_len = o.__map_len;
    o.__handle = posix::invalid_fd;
    micron::zero(&o.sd);
    o.__map_addr = nullptr;
    o.__map_len = 0;
    return *this;
  }

  volatile_t &
  operator=(const volatile_t &o)
  {
    if ( this == &o ) return *this;
    return *this = volatile_t(o);
  }

  volatile_t &
  operator=(fd_t src)
  {
    __alive();

    if ( src == __handle ) return *this;
    micron::zero(&sd);
    __clone_fd(src.fd);
    return *this;
  }

  volatile_t &
  operator=(const os_file &src)
  {
    return (*this = src.fd());
  }

  void
  close(void)
  {
    if ( __map_addr ) {      // do not leak a live mapping when the file closes
      micron::munmap(reinterpret_cast<addr_t *>(__map_addr), __map_len);
      __map_addr = nullptr;
      __map_len = 0;
    }
    if ( __handle.invalid() ) return;
    posix::close(__handle.fd);
    __handle.fd = posix::invalid_fd.fd;
  }

  bool
  valid(void) const noexcept
  {
    return __handle.open();
  }

  explicit
  operator bool(void) const noexcept
  {
    return valid();
  }

  fd_t
  fd(void) const noexcept
  {
    return __handle;
  }

  i32
  raw_fd(void) const noexcept
  {
    return __handle.fd;
  }

  const auto &
  name(void) const noexcept
  {
    return fname;
  }

  template<bool B = STAT_EXISTING>
  inline void
  stat(void) const
  {
    if constexpr ( B == STAT_EXISTING ) {
      if ( !micron::is_zero(&sd) ) return;
      __alive();
      if ( posix::fstat(__handle, sd) != 0 ) exc<except::io_error>("micron::volatile_t, fstat failed.");
    } else {
      __alive();
      if ( posix::fstat(__handle, sd) != 0 ) exc<except::io_error>("micron::volatile_t, fstat failed.");
    }
  }

  const stat_t &
  refresh_stat(void)
  {
    stat<STAT_OVERRIDE>();
    return sd;
  }

  inline auto
  size(void) const
  {
    __alive();
    stat();
    return sd.st_size;
  }

  posix::ino_t
  inode(void)
  {
    __alive();
    stat();
    return sd.st_ino;
  }

  posix::dev_t
  device(void)
  {
    __alive();
    stat();
    return sd.st_dev;
  }

  posix::nlink_t
  link_count(void)
  {
    __alive();
    stat();
    return sd.st_nlink;
  }

  posix::uid_t
  uid(void)
  {
    __alive();
    stat();
    return sd.st_uid;
  }

  posix::gid_t
  gid(void)
  {
    __alive();
    stat();
    return sd.st_gid;
  }

  posix::time_t
  mtime(void)
  {
    __alive();
    stat();
    return sd.st_mtime;
  }

  posix::time_t
  ctime(void)
  {
    __alive();
    stat();
    return sd.st_ctime;
  }

  posix::blksize_t
  blksize(void)
  {
    __alive();
    stat();
    return sd.st_blksize;
  }

  posix::blkcnt_t
  blocks(void)
  {
    __alive();
    stat();
    return sd.st_blocks;
  }

  posix::mode_t
  mode(void)
  {
    __alive();
    stat();
    return sd.st_mode;
  }

  inline linux_permissions
  permissions(void)
  {
    __alive();
    stat();
    linux_permissions perms = linux_permissions::from_mode(sd.st_mode);
    perms.setuid = (sd.st_mode & posix::s_isuid) != 0;
    perms.setgid = (sd.st_mode & posix::s_isgid) != 0;
    perms.sticky = (sd.st_mode & posix::s_isvtx) != 0;
    return perms;
  }

  inline void
  set_permissions(const linux_permissions &perms)
  {
    __alive();
    posix::fchmod(__handle, perms.full_mode());
    micron::zero(&sd);
  }

  bool
  is_empty(void)
  {
    return size() == 0;
  }

  template<typename T>
  max_t
  read(T *ptr, usize len) const
  {
    if ( __handle.invalid() ) return -error::bad_file_number;
    if ( !ptr && len ) return -error::invalid_arg;
    return posix::read(__handle.fd, static_cast<void *>(ptr), len);
  }

  template<typename T>
  max_t
  write(const T *ptr, usize len)
  {
    if ( __handle.invalid() ) return -error::bad_file_number;
    if ( !ptr && len ) return -error::invalid_arg;
    return __wrote(posix::write(__handle.fd, static_cast<const void *>(ptr), len));
  }

  template<typename T>
  max_t
  read_all(T *ptr, usize len) const
  {
    if ( __handle.invalid() ) return -error::bad_file_number;
    if ( !ptr && len ) return -error::invalid_arg;
    return posix::read_all(__handle, static_cast<void *>(ptr), len);
  }

  template<typename T>
  max_t
  write_all(const T *ptr, usize len)
  {
    if ( __handle.invalid() ) return -error::bad_file_number;
    if ( !ptr && len ) return -error::invalid_arg;
    // An error may follow a partial write.
    micron::zero(&sd);
    return posix::write_all(__handle, static_cast<const void *>(ptr), len);
  }

  template<is_iterable_container T>
  max_t
  read(T &buf) const
  {
    return __read_count(buf, read(buf.data(), __read_capacity(buf)));
  }

  template<is_iterable_container T>
  max_t
  write(const T &buf)
  {
    return write(buf.data(), buf.size() * sizeof(typename T::value_type));
  }

  template<is_iterable_container T>
    requires(!is_string<T>)
  max_t
  read_all(T &buf) const
  {
    return __read_count(buf, read_all(buf.data(), __read_capacity(buf)));
  }

  template<is_string T>
  max_t
  read_all(T &buf) const
  {
    return __read_count(buf, read_all(buf.data(), __read_capacity(buf)));
  }

  template<is_iterable_container T>
    requires(!is_string<T>)
  max_t
  write_all(const T &buf)
  {
    return write_all(buf.data(), buf.size() * sizeof(typename T::value_type));
  }

  template<is_string T>
  max_t
  write_all(const T &str)
  {
    return write_all(str.data(), str.size() * sizeof(typename T::value_type));
  }

  template<is_iterable_container T>
    requires(!is_string<T>)
  volatile_t &
  operator>>(T &buf)
  {
    rewind();
    read_all(buf);
    return *this;
  }

  template<is_string T>
  volatile_t &
  operator>>(T &str)
  {
    rewind();
    read_all(str);
    return *this;
  }

  template<is_string T>
  volatile_t &
  operator<<(const T &str)
  {
    write_all(str);
    return *this;
  }

  template<is_iterable_container T>
    requires(!is_string<T>)
  volatile_t &
  operator<<(const T &buf)
  {
    write_all(buf);
    return *this;
  }

  volatile_t &
  operator<<(const char *str)
  {
    if ( __handle.invalid() || str == nullptr ) return *this;
    write_all(str, micron::strlen(str));
    return *this;
  }

  template<is_iterable_container T>
  max_t
  pread(T &buf, usize len, posix::off64_t offset) const
  {
    if ( __handle.invalid() ) return -error::bad_file_number;
    void *p = __io_storage<false>(buf, len);
    if ( !p && len ) return -error::invalid_arg;
    return __read_count(buf, micron::pread(__handle.fd, p, len, offset));
  }

  template<is_iterable_container T>
  max_t
  pwrite(const T &buf, usize len, posix::off64_t offset)
  {
    if ( __handle.invalid() ) return -error::bad_file_number;
    void *p = __io_storage<true>(buf, len);
    if ( !p && len ) return -error::invalid_arg;
    return __wrote(micron::pwrite(__handle.fd, p, len, offset));
  }

  template<typename T>
  max_t
  pread(T &buf, usize len, posix::off64_t offset) const
  {
    if ( __handle.invalid() ) return -error::bad_file_number;
    void *p = __io_storage<false>(buf, len);
    if ( !p && len ) return -error::invalid_arg;
    return micron::pread(__handle.fd, p, len, offset);
  }

  template<typename T>
  max_t
  pwrite(const T &buf, usize len, posix::off64_t offset)
  {
    if ( __handle.invalid() ) return -error::bad_file_number;
    void *p = __io_storage<true>(buf, len);
    if ( !p && len ) return -error::invalid_arg;
    return __wrote(micron::pwrite(__handle.fd, p, len, offset));
  }

  posix::off64_t
  seek_to(posix::off64_t offset)
  {
    return posix::seek_to(__handle, offset);
  }

  posix::off64_t
  seek_by(posix::off64_t delta)
  {
    return posix::seek_by(__handle, delta);
  }

  posix::off64_t
  seek_end(posix::off64_t off = 0)
  {
    if ( off == -__INT64_MAX__ - 1 ) return -error::overflow;
    return posix::lseek(__handle, -off, posix::seek_end);
  }

  posix::off64_t
  tell(void) const
  {
    return posix::tell(__handle);
  }

  void
  rewind(void)
  {
    seek_to(0);
  }

  i32
  truncate(posix::off64_t length)
  {
    i32 r = posix::ftruncate(__handle, length);
    if ( r == 0 ) micron::zero(&sd);
    return r;
  }

  i32
  resize(posix::off64_t new_size)
  {
    return truncate(new_size);
  }

  i32
  clear(void)
  {
    i32 r = truncate(0);
    if ( r == 0 ) rewind();
    return r;
  }

  i32
  reserve(posix::off64_t size)
  {
    if ( size < 0 ) return -error::invalid_arg;
    if ( this->size() < size ) return truncate(size);
    return 0;
  }

  i32
  flush(void)
  {
    return posix::flush(__handle);
  }

  i32
  flush_data(void)
  {
    return posix::flush_data(__handle);
  }

  i32
  sync(void)
  {
    return flush();
  }

  void *
  map_ro(void) const
  {
    __alive();
    stat<STAT_OVERRIDE>();      // force a fresh size: a prior write may have grown the file past the cached sd
    if ( static_cast<u64>(sd.st_size) > ~usize{} ) return nullptr;
    usize sz = static_cast<usize>(sd.st_size);
    if ( sz == 0 ) return nullptr;
    void *p = micron::mmap(nullptr, sz, prot_read, map_shared, __handle.fd, 0);
    if ( micron::mmap_failed(p) ) return nullptr;
    if ( __map_addr ) micron::munmap(reinterpret_cast<addr_t *>(__map_addr), __map_len);      // drop a prior mapping (no leak)
    __map_addr = p;
    __map_len = sz;
    return p;
  }

  void *
  map_rw(void)
  {
    __alive();
    stat<STAT_OVERRIDE>();      // force a fresh size (see map_ro)
    if ( static_cast<u64>(sd.st_size) > ~usize{} ) return nullptr;
    usize sz = static_cast<usize>(sd.st_size);
    if ( sz == 0 ) return nullptr;
    void *p = micron::mmap(nullptr, sz, prot_read | prot_write, map_shared, __handle.fd, 0);
    if ( micron::mmap_failed(p) ) return nullptr;
    if ( __map_addr ) micron::munmap(reinterpret_cast<addr_t *>(__map_addr), __map_len);
    __map_addr = p;
    __map_len = sz;
    return p;
  }

  void
  unmap(void *addr, usize len)
  {
    // if this is the mapping we tracked, use the EXACT length we mapped (a caller-recomputed
    // size() can differ, and munmap of a too-large len tears down adjacent regions).
    if ( addr && addr == __map_addr ) {
      micron::munmap(reinterpret_cast<addr_t *>(__map_addr), __map_len);
      __map_addr = nullptr;
      __map_len = 0;
      return;
    }
    micron::munmap(reinterpret_cast<addr_t *>(addr), len);
  }

  void
  unmap(void)      // unmap the tracked mapping using its exact length
  {
    if ( __map_addr ) {
      micron::munmap(reinterpret_cast<addr_t *>(__map_addr), __map_len);
      __map_addr = nullptr;
      __map_len = 0;
    }
  }

  max_t
  sendfile_to(i32 dst_fd, usize count, posix::off64_t *offset = nullptr) const
  {
    if ( __handle.invalid() ) return -error::bad_file_number;
    return posix::sendfile(dst_fd, __handle.fd, offset, count);
  }

  max_t
  sendfile_to(fd_t dst, usize count, posix::off64_t *offset = nullptr) const
  {
    return sendfile_to(dst.fd, count, offset);
  }

  max_t
  sendfile_to(const os_file &dst, usize count, posix::off64_t *offset = nullptr) const
  {
    const max_t n = sendfile_to(dst.raw_fd(), count, offset);
    if ( n > 0 ) dst.invalidate_stat();
    return n;
  }

  max_t
  sendfile_all_to(i32 dst_fd) const
  {
    if ( __handle.invalid() ) return -error::bad_file_number;
    posix::off64_t off = 0;
    const auto bytes = size();
    while ( off < bytes ) {
      const auto remaining = bytes - off;
      const usize want = remaining > (1 << 30) ? (1 << 30) : static_cast<usize>(remaining);
      const max_t n = posix::sendfile(dst_fd, __handle.fd, &off, want);
      if ( n == -error::interrupted ) continue;
      if ( n < 0 ) return off ? off : n;
      if ( !n ) break;
    }
    return off;
  }

  max_t
  sendfile_all_to(fd_t dst) const
  {
    return sendfile_all_to(dst.fd);
  }

  max_t
  sendfile_all_to(const os_file &dst) const
  {
    const max_t n = sendfile_all_to(dst.raw_fd());
    if ( n > 0 ) dst.invalidate_stat();
    return n;
  }

  max_t
  sendfile_from(i32 src_fd, usize count, posix::off64_t *offset = nullptr)
  {
    if ( __handle.invalid() ) return -error::bad_file_number;
    return __wrote(posix::sendfile(__handle.fd, src_fd, offset, count));
  }

  max_t
  sendfile_from(fd_t src, usize count, posix::off64_t *offset = nullptr)
  {
    return sendfile_from(src.fd, count, offset);
  }

  max_t
  sendfile_from(const os_file &src, usize count, posix::off64_t *offset = nullptr)
  {
    return sendfile_from(src.raw_fd(), count, offset);
  }

  max_t
  splice_to(i32 dst_fd, usize count, posix::off64_t *src_off = nullptr, posix::off64_t *dst_off = nullptr, u32 flags = 0) const
  {
    if ( __handle.invalid() ) return -error::bad_file_number;
    return micron::splice(__handle.fd, src_off, dst_fd, dst_off, count, flags);
  }

  max_t
  splice_to(fd_t dst, usize count, posix::off64_t *src_off = nullptr, posix::off64_t *dst_off = nullptr, u32 flags = 0) const
  {
    return splice_to(dst.fd, count, src_off, dst_off, flags);
  }

  max_t
  splice_to(const os_file &dst, usize count, posix::off64_t *src_off = nullptr, posix::off64_t *dst_off = nullptr, u32 flags = 0) const
  {
    const max_t n = splice_to(dst.raw_fd(), count, src_off, dst_off, flags);
    if ( n > 0 ) dst.invalidate_stat();
    return n;
  }

  max_t
  splice_from(i32 src_fd, usize count, posix::off64_t *src_off = nullptr, posix::off64_t *dst_off = nullptr, u32 flags = 0)
  {
    if ( __handle.invalid() ) return -error::bad_file_number;
    return __wrote(micron::splice(src_fd, src_off, __handle.fd, dst_off, count, flags));
  }

  max_t
  splice_from(fd_t src, usize count, posix::off64_t *src_off = nullptr, posix::off64_t *dst_off = nullptr, u32 flags = 0)
  {
    return splice_from(src.fd, count, src_off, dst_off, flags);
  }

  max_t
  splice_from(const os_file &src, usize count, posix::off64_t *src_off = nullptr, posix::off64_t *dst_off = nullptr, u32 flags = 0)
  {
    return splice_from(src.raw_fd(), count, src_off, dst_off, flags);
  }

  // memfd <-> real fs is always cross-fs: needs >=5.3
  max_t
  copy_to(os_file &dst, usize count, posix::off64_t src_off = -1, posix::off64_t dst_off = -1) const
  {
    posix::off64_t *sp = (src_off < 0) ? nullptr : &src_off;
    posix::off64_t *dp = (dst_off < 0) ? nullptr : &dst_off;
    const max_t n = micron::copy_file_range(__handle.fd, sp, dst.raw_fd(), dp, count, 0u);
    if ( n > 0 ) dst.invalidate_stat();
    return n;
  }

  max_t
  copy_to(volatile_t &dst, usize count, posix::off64_t src_off = -1, posix::off64_t dst_off = -1) const
  {
    return dst.copy_from(*this, count, src_off, dst_off);
  }

  // cross-fs (real fs -> memfd): needs >=5.3
  max_t
  copy_from(const os_file &src, usize count, posix::off64_t src_off = -1, posix::off64_t dst_off = -1)
  {
    posix::off64_t *sp = (src_off < 0) ? nullptr : &src_off;
    posix::off64_t *dp = (dst_off < 0) ? nullptr : &dst_off;
    max_t r = micron::copy_file_range(src.raw_fd(), sp, __handle.fd, dp, count, 0u);
    if ( r > 0 ) micron::zero(&sd);
    return r;
  }

  max_t
  copy_from(const volatile_t &src, usize count, posix::off64_t src_off = -1, posix::off64_t dst_off = -1)
  {
    posix::off64_t *sp = (src_off < 0) ? nullptr : &src_off;
    posix::off64_t *dp = (dst_off < 0) ? nullptr : &dst_off;
    max_t r = micron::copy_file_range(src.__handle.fd, sp, __handle.fd, dp, count, 0u);
    if ( r > 0 ) micron::zero(&sd);
    return r;
  }

  fd_t
  dup(void) const
  {
    return fd_t{ micron::dup(__handle.fd) };
  }

  fd_t
  dup2(i32 target) const
  {
    return fd_t{ micron::dup2(__handle.fd, target) };
  }

  volatile_t
  clone(void) const
  {
    volatile_t v(fname.c_str(), mfd_cloexec);
    if ( valid() ) v.__clone_fd(__handle.fd);
    return v;
  }

  i32
  get_status_flags(void) const
  {
    return posix::fcntl(__handle.fd, posix::f_getfl);
  }

  i32
  set_status_flags(i32 flags)
  {
    return posix::fcntl(__handle.fd, posix::f_setfl, flags);
  }

  i32
  get_fd_flags(void) const
  {
    return posix::fcntl(__handle.fd, posix::f_getfd);
  }

  i32
  set_fd_flags(i32 flags)
  {
    return posix::fcntl(__handle.fd, posix::f_setfd, flags);
  }

  bool
  is_cloexec(void) const
  {
    i32 f = get_fd_flags();
    return f >= 0 && (f & 1);
  }

  i32
  set_cloexec(bool on = true)
  {
    i32 cur = get_fd_flags();
    if ( cur < 0 ) return cur;
    return set_fd_flags(on ? (cur | 1) : (cur & ~1));
  }

  bool
  is_nonblock(void) const
  {
    i32 f = get_status_flags();
    return f >= 0 && (f & posix::o_nonblock);
  }

  i32
  set_nonblock(bool on = true)
  {
    i32 cur = get_status_flags();
    if ( cur < 0 ) return cur;
    return set_status_flags(on ? (cur | posix::o_nonblock) : (cur & ~posix::o_nonblock));
  }

  template<typename... Args>
  auto
  fcntl(i32 cmd, Args &&...args)
  {
    return posix::fcntl(__handle.fd, cmd, args...);
  }

  i32
  add_seals(i32 seal_flags)
  {
    __alive();
    return posix::fcntl(__handle.fd, f_add_seals, seal_flags);
  }

  i32
  get_seals(void) const
  {
    __alive();
    return posix::fcntl(__handle.fd, f_get_seals);
  }

  i32
  seal_write(void)
  {
    return add_seals(f_seal_write | f_seal_grow | f_seal_shrink);
  }

  i32
  seal_all(void)
  {
    return add_seals(f_seal_write | f_seal_grow | f_seal_shrink | f_seal_seal);
  }

  bool
  is_write_sealed(void) const
  {
    i32 s = get_seals();
    return s >= 0 && (static_cast<u32>(s) & f_seal_write);
  }

  i32
  lock_shared(void)
  {
    posix::flock_t fl{ 0, static_cast<i16>(posix::seek_set), 0, 0, 0 };
    return posix::fcntl(__handle.fd, posix::f_setlkw, &fl);
  }

  i32
  lock_exclusive(void)
  {
    posix::flock_t fl{ 1, static_cast<i16>(posix::seek_set), 0, 0, 0 };
    return posix::fcntl(__handle.fd, posix::f_setlkw, &fl);
  }

  i32
  try_lock_shared(void)
  {
    posix::flock_t fl{ 0, static_cast<i16>(posix::seek_set), 0, 0, 0 };
    return posix::fcntl(__handle.fd, posix::f_setlk, &fl);
  }

  i32
  try_lock_exclusive(void)
  {
    posix::flock_t fl{ 1, static_cast<i16>(posix::seek_set), 0, 0, 0 };
    return posix::fcntl(__handle.fd, posix::f_setlk, &fl);
  }

  i32
  unlock(void)
  {
    posix::flock_t fl{ 2, static_cast<i16>(posix::seek_set), 0, 0, 0 };
    return posix::fcntl(__handle.fd, posix::f_setlk, &fl);
  }

  i32
  advise(posix::off64_t offset, posix::off64_t len, i32 advice)
  {
    return posix::fadvise(__handle, offset, len, advice);
  }

  i32
  advise_sequential(void)
  {
    return advise(0, 0, posix::fadv_sequential);
  }

  i32
  advise_random(void)
  {
    return advise(0, 0, posix::fadv_random);
  }

  i32
  advise_willneed(posix::off64_t offset, posix::off64_t len)
  {
    return advise(offset, len, posix::fadv_willneed);
  }

  i32
  advise_dontneed(posix::off64_t offset, posix::off64_t len)
  {
    return advise(offset, len, posix::fadv_dontneed);
  }

  max_t
  getxattr(const char *attr_name, void *value, usize sz) const
  {
    return posix::fgetxattr(__handle.fd, attr_name, value, sz);
  }

  i32
  setxattr(const char *attr_name, const void *value, usize sz, i32 flags = 0)
  {
    return posix::fsetxattr(__handle.fd, attr_name, value, sz, flags);
  }

  i32
  removexattr(const char *attr_name)
  {
    return posix::fremovexattr(__handle.fd, attr_name);
  }

  max_t
  listxattr(char *list, usize sz) const
  {
    return posix::flistxattr(__handle.fd, list, sz);
  }

  static volatile_t
  sealable(const char *name = "micron_volatile_sealed")
  {
    return volatile_t{ name, mfd_cloexec | mfd_allow_sealing };
  }

  static volatile_t
  with_size(posix::off64_t sz, const char *name = "micron_volatile")
  {
    volatile_t v{ name, mfd_cloexec };
    if ( i32 e = v.truncate(sz); e < 0 ) exc_e<except::io_error>(e, "micron::volatile_t, truncate failed.");
    return v;
  }

  static volatile_t
  from_file(const os_file &src, const char *name = "micron_volatile")
  {
    volatile_t v{ name, mfd_cloexec };
    v.__clone_fd(src.raw_fd());
    return v;
  }

  static volatile_t
  from_fd(fd_t src, const char *name = "micron_volatile")
  {
    volatile_t v{ name, mfd_cloexec };
    v.__clone_fd(src.fd);
    return v;
  }
};

inline volatile_t
make_volatile(const char *name = "micron_volatile")
{
  return volatile_t{ name };
}

inline volatile_t
make_volatile_sized(posix::off64_t sz, const char *name = "micron_volatile")
{
  return volatile_t::with_size(sz, name);
}

inline volatile_t
make_volatile_sealable(const char *name = "micron_volatile")
{
  return volatile_t::sealable(name);
}

inline volatile_t
make_volatile_from_file(const os_file &src)
{
  return volatile_t::from_file(src);
}

inline volatile_t
make_volatile_from_fd(fd_t src)
{
  return volatile_t::from_fd(src);
}

};      // namespace io
};      // namespace micron
