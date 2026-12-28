//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "iosys.hpp"

#include "../../concepts.hpp"
#include "../../except.hpp"
#include "../../memory_block.hpp"
#include "../../string/strings.hpp"
#include "../../types.hpp"

#include "../../bsd/io.hpp"
#include "../../bsd/io/inode.hpp"
#include "../../bsd/sys/fcntl.hpp"
#include "../../bsd/sys/ioctl.hpp"
#include "../bits.hpp"

#include "os_file.hpp"

namespace micron
{
namespace io
{
inline constexpr u32 diocgsectorsize = posix::io_read_command<u32>('d', 128);
inline constexpr u32 diocgmediasize = posix::io_read_command<i64>('d', 129);
inline constexpr u32 diocgflush = posix::io_default_command('d', 135);
inline constexpr u32 diocgdelete = posix::io_write_command<i64[2]>('d', 136);
inline constexpr u32 diocgstripesize = posix::io_read_command<i64>('d', 139);
inline constexpr u32 diocgstripeoffset = posix::io_read_command<i64>('d', 140);

struct block_info_t {
  u64 size_bytes;
  u64 size_sectors;
  u32 logical_block_size;
  u32 physical_block_size;
  u32 min_io_size;
  u32 optimal_io_size;
  i32 alignment_offset;
  u64 readahead_sectors;
  bool read_only;
};

struct block: public os_file {

  static constexpr usize default_buf_size = 65536u;      // 64 KB

  micron::buffer _buf;
  posix::off_t _buf_off;
  usize _buf_valid;
  bool _buf_dirty;

  mutable block_info_t _info;
  mutable bool _info_valid;

  ~block(void)
  {
    if ( _buf_dirty && __handle.open() ) flush_buf();      // never throw from the dtor (flush_buf->__alive throws on closed fd)
  }

  block() = delete;

  explicit block(const char *path, usize buf_sz = default_buf_size, modes m = modes::read)
      : os_file(), _buf(buf_sz), _buf_off(0), _buf_valid(0), _buf_dirty(false), _info{}, _info_valid(false)
  {
    __open_block(path, m);
  }

  template<is_string T>
  explicit block(const T &path, usize buf_sz = default_buf_size, modes m = modes::read) : block(path.c_str(), buf_sz, m)
  {
  }

  block(const block &o)
      : os_file(o), _buf(o._buf), _buf_off(o._buf_off), _buf_valid(o._buf_valid), _buf_dirty(false), _info(o._info),
        _info_valid(o._info_valid)
  {
  }

  block(block &&o) noexcept
      : os_file(micron::move(o)), _buf(micron::move(o._buf)), _buf_off(o._buf_off), _buf_valid(o._buf_valid), _buf_dirty(o._buf_dirty),
        _info(o._info), _info_valid(o._info_valid)
  {
    o._buf_off = 0;
    o._buf_valid = 0;
    o._buf_dirty = false;
    o._info_valid = false;
  }

  block &
  operator=(block &&o) noexcept
  {
    if ( this == &o ) return *this;
    if ( flush_buf() < 0 ) return *this;
    os_file::operator=(micron::move(o));
    _buf = micron::move(o._buf);
    _buf_off = o._buf_off;
    _buf_valid = o._buf_valid;
    _buf_dirty = o._buf_dirty;
    _info = o._info;
    _info_valid = o._info_valid;
    o._buf_off = 0;
    o._buf_valid = 0;
    o._buf_dirty = false;
    o._info_valid = false;
    return *this;
  }

  block &
  operator=(const block &o)
  {
    if ( this == &o ) return *this;
    if ( flush_buf() < 0 ) return *this;
    os_file::operator=(o);
    _buf = o._buf;
    _buf_off = o._buf_off;
    _buf_valid = o._buf_valid;
    _buf_dirty = false;
    _info = o._info;
    _info_valid = o._info_valid;
    return *this;
  }

  template<typename Arg>
  i32
  ioctl_t(u32 req, Arg *arg) const
  {
    alive_c();
    return static_cast<i32>(posix::ioctl(__handle.fd, req, arg));
  }

  i32
  ioctl_t(u32 req) const
  {
    alive_c();
    return static_cast<i32>(posix::ioctl(__handle.fd, req));
  }

  const micron::buffer &
  view(void) const noexcept
  {
    return _buf;
  }

  micron::buffer &
  view() noexcept
  {
    return _buf;
  }

  posix::off_t
  view_offset(void) const noexcept
  {
    return _buf_off;
  }

  usize
  view_valid(void) const noexcept
  {
    return _buf_valid;
  }

  usize
  view_capacity(void) const noexcept
  {
    return _buf.size();
  }

  bool
  view_dirty(void) const noexcept
  {
    return _buf_dirty;
  }

  void
  invalidate_buf() noexcept
  {
    _buf_valid = 0;
    _buf_dirty = false;
  }

  void
  resize_buf(usize new_sz)
  {
    if ( max_t r = flush_buf(); r < 0 ) exc_e<except::io_error>(static_cast<i32>(r), "micron::block, failed to flush before resizing.");
    _buf.recreate(new_sz);
    invalidate_buf();
  }

  max_t
  fill(posix::off_t dev_offset = 0)
  {
    return __fill(dev_offset, _buf.size());
  }

  max_t
  flush_buf(void)
  {
    if ( !_buf_dirty || !_buf_valid ) return 0;
    if ( i32 e = __check() ) return e;
    return __write_buffer(_buf_off);
  }

  max_t
  try_close()
  {
    if ( max_t e = flush_buf(); e < 0 ) return e;
    invalidate_buf();
    invalidate_info();
    return os_file::try_close();
  }

  void
  close()
  {
    (void)try_close();
  }

  bool
  buf_covers(posix::off_t offset, usize size) const noexcept
  {
    if ( _buf_valid == 0 || _buf_valid > _buf.size() ) return false;
    // overflow-safe: avoid the (offset + size) addition that can wrap and approve an
    // out-of-bounds cached copy when `size` is near-SIZE_MAX.
    if ( offset < _buf_off ) return false;
    const u64 delta = static_cast<u64>(offset) - static_cast<u64>(_buf_off);
    if ( delta > _buf_valid ) return false;
    return static_cast<u64>(size) <= static_cast<u64>(_buf_valid) - delta;
  }

  max_t
  write_buf(const void *src, usize size, posix::off_t dev_offset)
  {
    if ( !size ) return 0;
    if ( !src || !buf_covers(dev_offset, size) ) return -error::invalid_arg;
    usize delta = static_cast<usize>(dev_offset - _buf_off);
    micron::memmove(_buf.begin() + delta, static_cast<const byte *>(src), size);
    _buf_dirty = true;
    return static_cast<max_t>(size);
  }

  max_t
  read_buffered(void *dst, usize size, posix::off_t offset)
  {
    __alive();
    if ( !size ) return 0;
    if ( !dst ) return -error::invalid_arg;
    if ( buf_covers(offset, size) ) {
      usize delta = static_cast<usize>(offset - _buf_off);
      micron::memmove(static_cast<byte *>(dst), _buf.begin() + delta, size);
      return static_cast<max_t>(size);
    }
    max_t n = fill(offset);
    if ( n <= 0 ) return n;
    usize copy = static_cast<usize>(n) < size ? static_cast<usize>(n) : size;
    micron::memmove(static_cast<byte *>(dst), _buf.begin(), copy);
    return static_cast<max_t>(copy);
  }

  max_t
  read_block(u64 block_no)
  {
    __alive();
    return read_blocks(block_no, 1);
  }

  max_t
  read_blocks(u64 block_no, u32 count)
  {
    __alive();
    u32 bsz = __bsz();
    const auto off = __block_off(block_no);
    if ( off < 0 ) return off;
    if ( !count ) return 0;
    if ( count > ~usize{} / bsz ) return -error::overflow;
    const usize total = static_cast<usize>(count) * bsz;
    if ( total > static_cast<u64>(__INT64_MAX__ - off) ) return -error::overflow;
    if ( max_t e = flush_buf(); e < 0 ) return e;
    if ( _buf.size() < total ) resize_buf(total);
    return __fill(off, total);
  }

  max_t
  read_into(void *dst, usize size, posix::off_t offset) const
  {
    alive_c();
    return posix::pread(__handle.fd, dst, size, offset);
  }

  max_t
  read_block_into(void *dst, u64 block_no) const
  {
    alive_c();
    return read_blocks_into(dst, block_no, 1);
  }

  max_t
  read_blocks_into(void *dst, u64 block_no, u32 count) const
  {
    alive_c();
    u32 bsz = __bsz();
    const auto off = __block_off(block_no);
    if ( off < 0 ) return off;
    if ( count > ~usize{} / bsz ) return -error::overflow;
    return posix::pread(__handle.fd, dst, static_cast<usize>(count) * bsz, off);
  }

  max_t
  read_all_into(void *dst, usize cap) const
  {
    alive_c();
    const u64 dev = device_size();
    if ( !_info_valid ) return -error::io_error;
    if ( dev > static_cast<u64>(cap) || dev > __INT64_MAX__ ) return -error::file_too_big;
    if ( !dst && dev ) return -error::invalid_arg;
    usize done = 0;
    while ( done < dev ) {
      const max_t n = posix::pread(__handle.fd, static_cast<byte *>(dst) + done, static_cast<usize>(dev) - done, static_cast<posix::off64_t>(done));
      if ( n == -error::interrupted ) continue;
      if ( n < 0 ) return n;
      if ( !n ) break;
      done += static_cast<usize>(n);
    }
    return static_cast<max_t>(done);
  }

  max_t
  write_at(const void *src, usize size, posix::off_t offset)
  {
    __alive();
    if ( max_t e = flush_buf(); e < 0 ) return e;
    const max_t n = posix::pwrite(__handle.fd, src, size, offset);
    if ( n > 0 ) invalidate_buf();
    return n;
  }

  max_t
  write_block_from(const void *src, usize size, u64 block_no)
  {
    __alive();
    const auto off = __block_off(block_no);
    return off < 0 ? off : write_at(src, size, off);
  }

  max_t
  write_block(u64 block_no)
  {
    __alive();
    const auto off = __block_off(block_no);
    return off < 0 ? off : __write_buffer(off);
  }

  i32
  commit(void)
  {
    if ( _buf_dirty && _buf_valid > __INT_MAX__ ) return -error::overflow;
    return static_cast<i32>(flush_buf());
  }

  template<typename T>
  max_t
  readv_into(posix::iovec_t<T> &iov, i32 count) const
  {
    alive_c();
    return posix::readv(__handle, iov, count);
  }

  template<typename T>
  max_t
  writev_from(const posix::iovec_t<T> &iov, i32 count)
  {
    __alive();
    if ( max_t e = flush_buf(); e < 0 ) return e;
    const max_t n = posix::writev(__handle, iov, count);
    if ( n > 0 ) invalidate_buf();
    return n;
  }

  void
  query_info(void) const
  {
    alive_c();
    i64 size = 0, stripe = 0, offset = 0;
    u32 sector = 0;
    _info_valid = false;
    if ( posix::ioctl(__handle.fd, diocgmediasize, &size) < 0 || size < 0
         || posix::ioctl(__handle.fd, diocgsectorsize, &sector) < 0 || !sector ) {
      _info = {};
      return;
    }
    posix::ioctl(__handle.fd, diocgstripesize, &stripe);
    posix::ioctl(__handle.fd, diocgstripeoffset, &offset);
    _info.size_bytes = static_cast<u64>(size);
    _info.size_sectors = _info.size_bytes / sector;
    _info.logical_block_size = sector;
    _info.physical_block_size = sector;
    _info.min_io_size = sector;
    _info.optimal_io_size = stripe > 0 && stripe <= 0xffffffffLL ? static_cast<u32>(stripe) : sector;
    _info.alignment_offset = static_cast<i32>(offset);
    _info.read_only = (posix::fcntl(__handle.fd, posix::f_getfl, 0) & posix::o_accmode) == posix::o_rdonly;
    _info_valid = true;
  }

  void
  invalidate_info(void) const noexcept
  {
    _info_valid = false;
  }

  const block_info_t &
  info(void) const
  {
    if ( !_info_valid ) query_info();
    return _info;
  }

  u64
  device_size(void) const
  {
    return info().size_bytes;
  }

  u64
  sector_count(void) const
  {
    return info().size_sectors;
  }

  u32
  block_size(void) const
  {
    return info().logical_block_size;
  }

  u32
  physical_block_size(void) const
  {
    return info().physical_block_size;
  }

  u32
  min_io_size(void) const
  {
    return info().min_io_size;
  }

  u32
  optimal_io_size(void) const
  {
    return info().optimal_io_size;
  }

  i32
  alignment_offset(void) const
  {
    return info().alignment_offset;
  }

  bool
  is_read_only(void) const
  {
    return info().read_only;
  }

  u64
  block_count(void) const
  {
    u32 bsz = block_size();
    return bsz ? device_size() / bsz : 0;
  }

  posix::off_t
  block_offset(u64 n) const
  {
    return __block_off(n);
  }

  bool
  is_aligned(posix::off_t offset) const
  {
    u32 bsz = block_size();
    return offset >= 0 && bsz && (static_cast<u64>(offset) % bsz) == 0;
  }

  bool
  in_range(posix::off_t offset) const
  {
    return offset >= 0 && static_cast<u64>(offset) < device_size();
  }

  bool
  in_range(posix::off_t offset, u64 len) const
  {
    if ( offset < 0 ) return false;
    const u64 bytes = device_size();
    return static_cast<u64>(offset) <= bytes && len <= bytes - static_cast<u64>(offset);
  }

  u64
  get_readahead(void) const
  {
    alive_c();
    return info().readahead_sectors;
  }

  i32
  set_readahead(u64 sectors)
  {
    __alive();
    const u32 sector = __bsz();
    if ( sectors > 0x7fffffffu / sector ) return -error::overflow;
    const i32 r = posix::fcntl(__handle.fd, posix::f_readahead, static_cast<int>(sectors * sector));
    if ( r == 0 && _info_valid ) _info.readahead_sectors = sectors;
    return r;
  }

  max_t
  do_readahead(posix::off64_t offset, usize count) const
  {
    alive_c();
    if ( static_cast<u64>(count) > __INT64_MAX__ ) return -error::overflow;
    return posix::fadvise(__handle.fd, offset, static_cast<posix::off_t>(count), posix::fadv_willneed);
  }

  max_t
  readahead_blocks(u64 first_block, u32 count) const
  {
    alive_c();
    u32 bsz = __bsz();
    const auto off = __block_off(first_block);
    if ( off < 0 ) return off;
    if ( count > ~usize{} / bsz ) return -error::overflow;
    return do_readahead(off, static_cast<usize>(count) * bsz);
  }

  i32
  fadvise(i32 advice) const
  {
    return posix::fadvise(__handle.fd, 0, 0, advice);
  }

  i32
  advise_sequential(void) const
  {
    return fadvise(posix::fadv_sequential);
  }

  i32
  advise_random(void) const
  {
    return fadvise(posix::fadv_random);
  }

  i32
  advise_normal(void) const
  {
    return fadvise(posix::fadv_normal);
  }

  i32
  advise_willneed(posix::off_t offset, posix::off_t len) const
  {
    return posix::fadvise(__handle.fd, offset, len, posix::fadv_willneed);
  }

  i32
  advise_dontneed(posix::off_t offset, posix::off_t len) const
  {
    return posix::fadvise(__handle.fd, offset, len, posix::fadv_dontneed);
  }

  i32
  advise_noreuse(posix::off_t offset, posix::off_t len) const
  {
    return posix::fadvise(__handle.fd, offset, len, posix::fadv_noreuse);
  }

  i32
  advise_willneed_block(u64 first_block, u32 count) const
  {
    const auto off = __block_off(first_block);
    if ( off < 0 ) return static_cast<i32>(off);
    const u64 bytes = static_cast<u64>(count) * __bsz();
    if ( bytes > __INT64_MAX__ ) return -error::overflow;
    return count ? posix::fadvise(__handle.fd, off, static_cast<posix::off_t>(bytes), posix::fadv_willneed) : 0;
  }

  i32
  advise_dontneed_block(u64 first_block, u32 count) const
  {
    const auto off = __block_off(first_block);
    if ( off < 0 ) return static_cast<i32>(off);
    const u64 bytes = static_cast<u64>(count) * __bsz();
    if ( bytes > __INT64_MAX__ ) return -error::overflow;
    return count ? posix::fadvise(__handle.fd, off, static_cast<posix::off_t>(bytes), posix::fadv_dontneed) : 0;
  }

  i32
  discard(posix::off_t offset, u64 len)
  {
    __alive();
    if ( !in_range(offset, len) ) return -error::invalid_arg;
    if ( !len ) return 0;
    if ( max_t e = flush_buf(); e < 0 ) return static_cast<i32>(e);
    i64 range[2] = { offset, static_cast<i64>(len) };
    const i32 e = posix::ioctl(__handle.fd, diocgdelete, range);
    if ( !e ) invalidate_buf();
    return e;
  }

  i32
  zero_out(posix::off_t offset, u64 len)
  {
    __alive();
    const u32 sector = __bsz();
    if ( !in_range(offset, len) || offset % sector || len % sector ) return -error::invalid_arg;
    if ( !len ) return 0;
    if ( max_t e = flush_buf(); e < 0 ) return static_cast<i32>(e);
    const usize chunk = sector > default_buf_size ? sector : (default_buf_size / sector) * sector;
    byte *zeros = micron::bytemap(chunk);
    if ( micron::mmap_failed(zeros) ) return -error::out_of_memory;
    invalidate_buf();
    i32 status = 0;
    while ( len ) {
      const auto n = posix::pwrite(__handle.fd, zeros, len < chunk ? static_cast<usize>(len) : chunk, offset);
      if ( n == -error::interrupted ) continue;
      if ( n <= 0 ) {
        status = n < 0 ? static_cast<i32>(n) : -error::io_error;
        break;
      }
      offset += n;
      len -= static_cast<u64>(n);
    }
    micron::munmap(reinterpret_cast<addr_t *>(zeros), chunk);
    return status;
  }

  i32
  discard_block(u64 n)
  {
    return discard(block_offset(n), __bsz());
  }

  i32
  discard_blocks(u64 n, u32 c)
  {
    return discard(block_offset(n), static_cast<u64>(c) * __bsz());
  }

  i32
  zero_block(u64 n)
  {
    return zero_out(block_offset(n), __bsz());
  }

  i32
  zero_blocks(u64 n, u32 c)
  {
    return zero_out(block_offset(n), static_cast<u64>(c) * __bsz());
  }

  i32
  flush_cache(void)
  {
    __alive();
    if ( max_t e = flush_buf(); e < 0 ) return static_cast<i32>(e);
    const i32 e = posix::ioctl(__handle.fd, diocgflush);
    if ( !e ) invalidate_buf();
    return e;
  }

  i32
  flush_data(void)
  {
    __alive();
    if ( max_t e = flush_buf(); e < 0 ) return static_cast<i32>(e);
    return static_cast<i32>(posix::fdatasync(__handle.fd));
  }

  i32
  fsync(void)
  {
    __alive();
    if ( max_t e = flush_buf(); e < 0 ) return static_cast<i32>(e);
    return static_cast<i32>(posix::fsync(__handle.fd));
  }

  posix::off_t
  seek_to_block(u64 n)
  {
    __alive();
    const auto off = block_offset(n);
    return off < 0 ? off : posix::seek_to(__handle, off);
  }

  u64
  current_block(void) const
  {
    alive_c();
    posix::off_t pos = posix::tell(__handle);
    u32 bsz = __bsz();
    return pos >= 0 && bsz ? static_cast<u64>(pos) / static_cast<u64>(bsz) : 0;
  }

  max_t
  advance(void)
  {
    __alive();
    const usize step = _buf_valid ? _buf_valid : _buf.size();
    if ( _buf_off < 0 || step > static_cast<u64>(__INT64_MAX__ - _buf_off) ) return -error::overflow;
    posix::off_t next = _buf_off + static_cast<posix::off_t>(step);
    if ( static_cast<u64>(next) >= device_size() ) return 0;
    return fill(next);
  }

  void
  rewind_view() noexcept
  {
    invalidate_buf();
    _buf_off = 0;
  }

  bool
  at_end(void) const
  {
    if ( _buf_valid == 0 ) return true;
    return (static_cast<u64>(_buf_off) + _buf_valid) >= device_size();
  }

  static block
  open_ro(const char *path, usize buf_sz = default_buf_size)
  {
    return block{ path, buf_sz, modes::read };
  }

  static block
  open_rw(const char *path, usize buf_sz = default_buf_size)
  {
    return block{ path, buf_sz, modes::readwrite };
  }

  static block
  open_direct(const char *path, usize buf_sz = default_buf_size)
  {
    return block{ path, buf_sz, modes::largeread };
  }

  template<is_string T>
  static block
  open_ro(const T &p, usize b = default_buf_size)
  {
    return open_ro(p.c_str(), b);
  }

  template<is_string T>
  static block
  open_rw(const T &p, usize b = default_buf_size)
  {
    return open_rw(p.c_str(), b);
  }

  template<is_string T>
  static block
  open_direct(const T &p, usize b = default_buf_size)
  {
    return open_direct(p.c_str(), b);
  }

private:
  inline void
  alive_c(void) const
  {
    if ( __handle.fd < 0 ) exc<except::io_error>("micron::block, fd isn't open.");      // any negative fd is invalid, not just -1
  }

  u32
  __bsz(void) const
  {
    if ( !_info_valid ) query_info();
    return _info.logical_block_size ? _info.logical_block_size : 512u;
  }

  posix::off_t
  __block_off(u64 n) const
  {
    const u32 bsz = __bsz();
    if ( n > static_cast<u64>(__INT64_MAX__) / bsz ) return -error::overflow;
    return static_cast<posix::off_t>(n * bsz);
  }

  max_t
  __fill(posix::off_t off, usize count)
  {
    if ( i32 e = __check() ) return e;
    if ( off < 0 ) return -error::invalid_arg;
    if ( max_t e = flush_buf(); e < 0 ) return e;
    const max_t n = posix::pread(__handle.fd, _buf.begin(), count, off);
    if ( n >= 0 ) {
      _buf_off = off;
      _buf_valid = static_cast<usize>(n);
    }
    return n;
  }

  max_t
  __write_buffer(posix::off_t off)
  {
    if ( _buf_valid > _buf.size() || off < 0 ) return -error::invalid_arg;
    if ( _buf_valid > static_cast<u64>(__INT64_MAX__ - off) ) return -error::overflow;
    usize done = 0;
    while ( done < _buf_valid ) {
      const max_t n = posix::pwrite(__handle.fd, _buf.begin() + done, _buf_valid - done, off + static_cast<posix::off_t>(done));
      if ( n == -error::interrupted ) continue;
      if ( n <= 0 ) return n ? n : -error::io_error;
      done += static_cast<usize>(n);
    }
    _buf_off = off;
    _buf_dirty = false;
    return static_cast<max_t>(done);
  }

  void
  __open_block(const char *str, const modes mode)
  {
    if ( !posix::verify(str) ) exc<except::io_error>("micron::block, malformed path.");
    if ( !posix::is_char_device(str) ) exc<except::io_error>("micron::block, path is not a block device.");

    i32 flags = 0;
    switch ( mode ) {
    case modes::read:
    case modes::quiet:
      flags = posix::o_rdonly | posix::o_cloexec;
      break;
    case modes::largeread:
      flags = posix::o_rdonly | posix::o_direct | posix::o_largefile | posix::o_cloexec;
      break;
    case modes::large:
      flags = posix::o_rdwr | posix::o_direct | posix::o_largefile | posix::o_cloexec;
      break;
    case modes::readwrite:
      flags = posix::o_rdwr | posix::o_sync | posix::o_cloexec;
      break;
    default:
      flags = posix::o_rdonly | posix::o_cloexec;
      break;
    }

    __handle.fd = posix::open(str, flags | posix::o_largefile);
    if ( __handle.has_error() ) exc_e<except::io_error>(__handle.fd, "micron::block, failed to open device.");
    if ( !posix::is_char_device(__handle) ) exc<except::io_error>("micron::block, opened descriptor is not a character device.");

    query_info();
    if ( !_info_valid ) {
      posix::close(__handle.fd);
      __handle.fd = -1;
      exc<except::io_error>("micron::block, device does not report disk geometry.");
    }
    fname = str;
    micron::zero(&sd);
  }
};

inline block
open_block_ro(const char *path, usize buf_sz = block::default_buf_size)
{
  return block::open_ro(path, buf_sz);
}

inline block
open_block_rw(const char *path, usize buf_sz = block::default_buf_size)
{
  return block::open_rw(path, buf_sz);
}

inline block
open_block_direct(const char *path, usize buf_sz = block::default_buf_size)
{
  return block::open_direct(path, buf_sz);
}

template<is_string T>
inline block
open_block_ro(const T &path, usize buf_sz = block::default_buf_size)
{
  return block::open_ro(path.c_str(), buf_sz);
}

template<is_string T>
inline block
open_block_rw(const T &path, usize buf_sz = block::default_buf_size)
{
  return block::open_rw(path.c_str(), buf_sz);
}

template<is_string T>
inline block
open_block_direct(const T &path, usize buf_sz = block::default_buf_size)
{
  return block::open_direct(path.c_str(), buf_sz);
}

};      // namespace io
};      // namespace micron
