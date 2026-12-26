//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"
#include "../memory_block.hpp"
#include "../string/strings.hpp"

#include "file.hpp"
#include "stream.hpp"

// ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
// io::cached_file<T>
// resident whole-file editing

namespace micron
{
namespace io
{

template<is_string T = micron::string> class cached_file: public file
{
  T data;
  usize __cursor;

  static constexpr usize __width = sizeof(typename T::value_type);

  usize
  __end_position() const
  {
    const auto end = size();
    if ( end < 0 || static_cast<u64>(end) > __SIZE_MAX__ )
      exc<except::io_error>("micron::io::cached_file: file position exceeds cursor range");
    return static_cast<usize>(end);
  }

  i32
  __prepare(u64 bytes)
  {
    if ( bytes > __SIZE_MAX__ - __width ) return -error::overflow;
    if ( bytes % __width ) return -error::invalid_arg;
    const usize capacity = static_cast<usize>(bytes) / __width + 1;
    if constexpr ( requires { data.reserve(capacity); } ) data.reserve(capacity);
    if ( capacity > data.max_size() ) return -error::file_too_big;
    return 0;
  }

  template<typename Fn>
  max_t
  __load(usize chunk_sz, Fn &&tap)
  {
    if ( !chunk_sz ) return -error::invalid_arg;
    if ( i32 e = stat<STAT_OVERRIDE>() ) return e;
    if ( i32 e = __prepare(static_cast<u64>(sd.st_size)) ) return e;
    const usize need = static_cast<usize>(sd.st_size);
    byte *p = reinterpret_cast<byte *>(data.data());
    usize got = 0;
    data._buf_set_length(0);
    while ( got < need ) {
      const usize want = chunk_sz < need - got ? chunk_sz : need - got;
      const max_t n = posix::pread(__handle.fd, p + got, want, static_cast<posix::off64_t>(got));
      if ( n == -error::interrupted ) continue;
      if ( n <= 0 ) {
        data._buf_set_length(got / __width);
        return n < 0 ? n : -error::io_error;
      }
      tap(p + got, static_cast<usize>(n));
      got += static_cast<usize>(n);
    }
    data._buf_set_length(got / __width);
    return static_cast<max_t>(got);
  }

  max_t
  __write_at(const byte *ptr, usize len, posix::off64_t off, usize &done)
  {
    if ( off < 0 || len > static_cast<u64>(__INT64_MAX__ - off) ) return -error::overflow;
    while ( done < len ) {
      const max_t n = posix::pwrite(__handle.fd, ptr + done, len - done, off + static_cast<posix::off64_t>(done));
      if ( n == -error::interrupted ) continue;
      if ( n <= 0 ) return n < 0 ? n : -error::io_error;
      if ( !done ) invalidate_stat();
      done += static_cast<usize>(n);
    }
    return static_cast<max_t>(done);
  }

public:
  ~cached_file() = default;

  cached_file() : file(), data(), __cursor(0) { }

  cached_file(const T &name, const io::modes mode)
      : file(name, mode), data(), __cursor(mode == io::modes::append || mode == io::modes::appendread ? __end_position() : 0)
  {
  }

  cached_file(const char *name, const io::modes mode)
      : file(name, mode), data(), __cursor(mode == io::modes::append || mode == io::modes::appendread ? __end_position() : 0)
  {
  }

  template<usize M>
  cached_file(const char (&name)[M], const io::modes mode)
      : file(name, mode), data(), __cursor(mode == io::modes::append || mode == io::modes::appendread ? __end_position() : 0)
  {
  }

  // prior buffered open signature; the internal scratch buffer is gone
  cached_file(const T &name, const io::modes mode, const usize) : cached_file(name, mode) { }

  cached_file(const char *name, const io::modes mode, const usize) : cached_file(name, mode) { }

  template<usize M> cached_file(const char (&name)[M], const io::modes mode, const usize) : cached_file(name, mode) { }

  cached_file(const T &name) : file(name, io::modes::read), data(), __cursor(0) { }

  cached_file(const char *name) : file(name, io::modes::read), data(), __cursor(0) { }

  template<usize M> cached_file(const char (&name)[M]) : file(name, io::modes::read), data(), __cursor(0) { }

  cached_file(const cached_file &o) : file(o), data(o.data), __cursor(o.__cursor) { }

  cached_file(cached_file &&o) : file(micron::move(o)), data(micron::move(o.data)), __cursor(o.__cursor) { o.__cursor = 0; }

  cached_file &
  operator=(const cached_file &o)
  {
    if ( this == &o ) return *this;
    file::operator=(o);
    data = o.data;
    __cursor = o.__cursor;
    return *this;
  }

  cached_file &
  operator=(cached_file &&o)
  {
    if ( this == &o ) return *this;
    file::operator=(micron::move(o));
    data = micron::move(o.data);
    __cursor = o.__cursor;
    o.__cursor = 0;
    return *this;
  }

  bool
  operator==(const cached_file &o)
  {
    return __handle.fd == o.__handle.fd;
  }

  void
  reopen(const T &name, const io::modes mode)
  {
    file next(name, mode);
    file::operator=(micron::move(next));
    data.clear();
    __cursor = (mode == io::modes::append || mode == io::modes::appendread ? __end_position() : 0);
  }

  void
  reopen(const char *name, const io::modes mode)
  {
    file next(name, mode);
    file::operator=(micron::move(next));
    data.clear();
    __cursor = (mode == io::modes::append || mode == io::modes::appendread ? __end_position() : 0);
  }

  void
  reopen(const T &name)
  {
    reopen(name, io::modes::read);
  }

  void
  reopen(const char *name)
  {
    reopen(name, io::modes::read);
  }

  // prior buffered reopen signature; size accepted and ignored
  void
  reopen(const T &name, const io::modes mode, const usize)
  {
    reopen(name, mode);
  }

  void
  reopen(const char *name, const io::modes mode, const usize)
  {
    reopen(name, mode);
  }

  //%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // resident-content verbs
  void
  clear(void)
  {
    data.clear();
    data._buf_set_length(0);
  }

  void
  swap(cached_file &o)
  {
    micron::swap(data, o.data);
    micron::swap(__cursor, o.__cursor);
    micron::swap(fname, o.fname);
    micron::swap(__handle, o.__handle);
    micron::swap(sd, o.sd);
  }

  // load the whole file into the resident buffer
  max_t
  load(void)
  {
    return __load(__SIZE_MAX__, [](byte *, usize) {});
  }

  // growth loop for virtual (/proc, /sys) files that fstat to size 0
  max_t
  load_kernel(void)
  {
    if ( i32 __e = __check() ) [[unlikely]]
      return __e;
    data.clear();
    byte chunk[4096];
    usize total = 0;
    posix::off64_t off = 0;
    for ( ;; ) {
      max_t r = posix::pread(__handle.fd, chunk, sizeof(chunk), off);
      if ( r < 0 ) [[unlikely]] {
        if ( -r == error::interrupted ) continue;
        return r;
      }
      if ( r == 0 ) break;
      for ( max_t i = 0; i < r; ++i ) data.push_back(static_cast<typename T::value_type>(chunk[i]));
      total += static_cast<usize>(r);
      off += r;
    }
    return static_cast<max_t>(total);
  }

  max_t
  read_bytes(usize sz)
  {
    if ( i32 e = __check() ) return e;
    if ( sz > __SIZE_MAX__ - __cursor || static_cast<u64>(__cursor) + sz > __INT64_MAX__ ) return -error::overflow;
    const usize old = data.size() * __width;
    if ( sz > __SIZE_MAX__ - old ) return -error::overflow;
    if ( i32 e = __prepare(old + sz) ) return e;
    byte *p = reinterpret_cast<byte *>(data.data());
    usize total = 0;
    while ( total < sz ) {
      const max_t r = posix::pread(__handle.fd, p + old + total, sz - total, static_cast<posix::off64_t>(__cursor + total));
      if ( r == -error::interrupted ) continue;
      if ( r < 0 && !total ) return r;
      if ( r <= 0 ) break;
      total += static_cast<usize>(r);
    }
    if ( total % __width ) {
      data._buf_set_length(old / __width);
      return -error::io_error;
    }
    data._buf_set_length((old + total) / __width);
    __cursor += total;
    return static_cast<max_t>(total);
  }

  // persist the resident buffer at the logical cursor; content stays resident
  max_t
  write(void)
  {
    if ( i32 e = __check() ) return e;
    const usize len = data.size() * __width;
    if ( len > __SIZE_MAX__ - __cursor ) return -error::overflow;
    usize done = 0;
    const max_t n = __write_at(reinterpret_cast<const byte *>(data.data()), len, static_cast<posix::off64_t>(__cursor), done);
    __cursor += done;
    return n;
  }

  // expose the porcelain universal marshalling alongside the resident verbs
  using file::read;
  using file::write;

  // persist + release the resident buffer
  max_t
  flush(void)
  {
    max_t n = write();
    if ( n >= 0 ) clear();
    return n;
  }

  //%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // resident accessors
  usize
  count(void) const
  {
    return data.size();
  }

  void
  push_copy(const T &str)
  {
    data = str;
  }

  void
  push(T &&str)
  {
    data = micron::move(str);
  }

  auto
  pull(void)
  {
    auto t = micron::move(data);
    data = T();
    return t;
  }

  const auto &
  get(void) const
  {
    return data;
  }

  // mutate the resident buffer in place; persisting stays explicit
  template<typename Fn>
    requires(micron::invocable<Fn, T &> && micron::is_void_v<micron::invoke_result_t<Fn, T &>>)
  cached_file &
  modify(Fn &&fn)
  {
    micron::forward<Fn>(fn)(data);
    return *this;
  }

  // pure form: data = fn(data)
  template<typename Fn>
    requires fn_codomain<Fn, T>
  cached_file &
  modify(Fn &&fn)
  {
    data = micron::forward<Fn>(fn)(micron::move(data));
    return *this;
  }

  auto
  get_fd(void) const
  {
    return __handle.fd;
  }

  auto
  load_and_pull(void)
  {
    if ( stat<STAT_OVERRIDE>() ) return T{};
    const auto n = sd.st_size == 0 && is_system_virtual() ? load_kernel() : load();
    return n < 0 ? T{} : pull();
  }

  //%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // logical cursor
  cached_file &
  set(const usize s)
  {
    __cursor = s;
    return *this;
  }

  cached_file &
  set_start(void)
  {
    __cursor = 0;
    return *this;
  }

  cached_file &
  set_end(void)
  {
    __cursor = __end_position();
    return *this;
  }

  usize
  seek_pos(void) const
  {
    return __cursor;
  }

  //%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // stream-ish sugar over the resident buffer
  cached_file &
  operator>>(T &str)
  {
    str = load_and_pull();
    return *this;
  }

  cached_file &
  operator<<(T &&str)
  {
    push(micron::move(str));
    write();
    return *this;
  }

  cached_file &
  operator<<(const T &str)
  {
    push_copy(str);
    write();
    return *this;
  }

  cached_file &
  operator=(T &&str)
  {
    push(micron::move(str));
    write();
    return *this;
  }

  cached_file &
  operator=(const T &str)
  {
    push_copy(str);
    write();
    return *this;
  }

  //%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // appenders
  max_t
  append_raw(const byte *ptr, usize len)
  {
    if ( !ptr && len ) return -error::invalid_arg;
    if ( i32 e = stat<STAT_OVERRIDE>() ) return e;
    usize done = 0;
    return __write_at(ptr, len, sd.st_size, done);
  }

  template<is_string Tp>
  max_t
  append_raw(const Tp &str)
  {
    return append_raw(reinterpret_cast<const byte *>(str.c_str()), str.size() * sizeof(typename Tp::value_type));
  }

  template<is_string Tp>
  max_t
  append(const Tp &str)
  {
    return append_raw(str);
  }

  // append the whole contents of another cached_file
  template<is_string U>
  max_t
  append_file(const cached_file<U> &other, usize chunk_sz = 65536u)
  {
    if ( !chunk_sz ) return -error::invalid_arg;
    if ( i32 e = other.template stat<STAT_OVERRIDE>() ) return e;
    const auto src_sz = other.sd.st_size;
    if ( i32 e = stat<STAT_OVERRIDE>() ) return e;
    const auto dst_off = sd.st_size;
    if ( src_sz < 0 || dst_off < 0 || src_sz > __INT64_MAX__ - dst_off ) return -error::overflow;
    micron::buffer win(chunk_sz);
    posix::off64_t off = 0;
    // A self-append must stop at the old EOF, including in the final partial chunk.
    while ( off < src_sz ) {
      const usize want = static_cast<u64>(src_sz - off) < chunk_sz ? static_cast<usize>(src_sz - off) : chunk_sz;
      const max_t n = posix::pread(other.get_fd(), win.begin(), want, off);
      if ( n == -error::interrupted ) continue;
      if ( n <= 0 ) return n < 0 ? n : -error::io_error;
      usize done = 0;
      if ( max_t r = __write_at(win.begin(), static_cast<usize>(n), dst_off + off, done); r < 0 ) return r;
      off += n;
    }
    return off;
  }

  //%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // whole-file helpers
  max_t
  copy_to(const char *dest_path, usize chunk_sz = 65536u) const
  {
    if ( !chunk_sz || !dest_path ) return -error::invalid_arg;
    if ( i32 e = stat<STAT_OVERRIDE>() ) return e;
    if ( sd.st_size < 0 ) return -error::overflow;
    if ( !posix::__impl::stat_is_reg(sd) ) return -error::invalid_arg;
    const auto src_sz = sd.st_size;
    posix::auto_fd out{ posix::open_flags(dest_path, posix::o_wronly | posix::o_create | posix::o_cloexec | posix::o_largefile,
                                         sd.st_mode & 0777u) };
    if ( !out ) return out.raw();
    stat_t dst{};
    if ( i32 e = posix::fstat(out.fd, dst) ) return e;
    if ( posix::is_same_file(sd, dst) ) return -error::invalid_arg;
    micron::buffer win(chunk_sz);
    posix::off64_t off = 0;
    while ( !src_sz || off < src_sz ) {
      const usize want = src_sz && static_cast<u64>(src_sz - off) < chunk_sz ? static_cast<usize>(src_sz - off) : chunk_sz;
      const max_t n = posix::pread(__handle.fd, win.begin(), want, off);
      if ( n == -error::interrupted ) continue;
      if ( n < 0 ) return n;
      if ( !n ) {
        if ( src_sz ) return -error::io_error;
        break;
      }
      if ( n > __INT64_MAX__ - off ) return -error::overflow;
      const max_t written = posix::write_all(out.fd, win.begin(), static_cast<usize>(n));
      if ( written != n ) return written < 0 ? written : -error::io_error;
      off += n;
    }
    if ( posix::__impl::stat_is_reg(dst) && dst.st_size > off ) {
      if ( i32 e = posix::ftruncate(out.fd, off) ) return e;
    }
    if ( i32 e = posix::close_fd(out.fd) ) return e;
    return off;
  }

  template<is_string Tp>
  max_t
  copy_to(const Tp &dest_path, usize chunk_sz = 65536u) const
  {
    return copy_to(dest_path.c_str(), chunk_sz);
  }

  // three-way byte comparison: -1 / 0 / 1, or negative errno < -1 on failure
  template<is_string U>
  i32
  compare_to(const cached_file<U> &other, usize chunk_sz = 65536u) const
  {
    if ( !chunk_sz ) return -error::invalid_arg;
    if ( i32 e = stat<STAT_OVERRIDE>() ) return e < -1 ? e : -error::io_error;
    if ( i32 e = other.template stat<STAT_OVERRIDE>() ) return e < -1 ? e : -error::io_error;
    if ( sd.st_size < 0 || other.sd.st_size < 0 ) return -error::overflow;
    const u64 a_sz = sd.st_size, b_sz = other.sd.st_size;
    u64 scan = 0;
    micron::buffer wa(chunk_sz), wb(chunk_sz);

    while ( scan < a_sz && scan < b_sz ) {
      usize take = chunk_sz < (a_sz - scan) ? chunk_sz : static_cast<usize>(a_sz - scan);
      take = take < (b_sz - scan) ? take : static_cast<usize>(b_sz - scan);

      max_t na = posix::pread(__handle.fd, wa.begin(), take, static_cast<posix::off64_t>(scan));
      if ( na < 0 ) {
        if ( -na == error::interrupted ) continue;
        i32 e = static_cast<i32>(na);
        return e < -1 ? e : -error::io_error;      // real error -> errno (<-1), never a bogus verdict
      }
      max_t nb = posix::pread(other.get_fd(), wb.begin(), take, static_cast<posix::off64_t>(scan));
      if ( nb < 0 ) {
        if ( -nb == error::interrupted ) continue;
        i32 e = static_cast<i32>(nb);
        return e < -1 ? e : -error::io_error;
      }
      if ( na == 0 || nb == 0 ) return -error::io_error;

      usize cmp_n = static_cast<usize>(na) < static_cast<usize>(nb) ? static_cast<usize>(na) : static_cast<usize>(nb);

      for ( usize i = 0; i < cmp_n; ++i ) {
        if ( wa[i] < wb[i] ) return -1;
        if ( wa[i] > wb[i] ) return 1;
      }
      scan += cmp_n;
    }

    if ( a_sz < b_sz ) return -1;
    if ( a_sz > b_sz ) return 1;
    return 0;
  }

  // load with a tap: fn observes every chunk as it streams into the resident buffer
  template<io::intercept_fn Fn>
  max_t
  load_intercepted(Fn &&fn, usize chunk_sz = 65536u)
  {
    return __load(chunk_sz, micron::forward<Fn>(fn));
  }

  template<int SZ, int CK, bool IS>
  max_t
  flush_to_stream(io::stream<SZ, CK, IS> &s) const
  {
    const auto before = s.size();
    s.append(reinterpret_cast<const byte *>(data.data()), data.size() * __width);
    return static_cast<max_t>(s.size() - before);
  }

  //%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // truncation with cursor clamping
  max_t
  truncate(usize new_size)
  {
    if ( i32 __e = __check() ) [[unlikely]]
      return __e;
    i32 r = static_cast<i32>(posix::ftruncate(__handle.fd, static_cast<posix::off64_t>(new_size)));
    if ( r != 0 ) [[unlikely]]
      return r;
    invalidate_stat();
    if ( __cursor > new_size ) __cursor = new_size;
    return 0;
  }

  //%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // metadata passthrough renames
  bool
  empty(void)
  {
    return size() == 0;
  }

  posix::mode_t
  permissions_mode(void)
  {
    return mode();
  }

  io::linux_permissions
  perms(void)
  {
    return permissions();
  }

  posix::uid_t
  owner(void)
  {
    return uid();
  }

  posix::gid_t
  group(void)
  {
    return gid();
  }

  posix::ino64_t
  inode_number(void)
  {
    return inode();
  }

  posix::nlink_t
  hard_links(void)
  {
    return link_count();
  }

  time64_t
  modified_time(void)
  {
    return mtime();
  }

  time64_t
  accessed_time(void)
  {
    return atime();
  }

  time64_t
  changed_time(void)
  {
    return ctime();
  }

  bool
  owned_by_me(void) const
  {
    return posix::is_owned_by(__handle, posix::getuid());
  }

  max_t
  sync(void) const
  {
    if ( i32 __e = __check() ) [[unlikely]]
      return __e;
    if ( i32 e = posix::fsync(__handle.fd) ) return e;
    return posix::syncfs(__handle.fd);
  }
};

};      // namespace io

};      // namespace micron
