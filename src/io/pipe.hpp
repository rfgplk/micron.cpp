//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"
#include "../except.hpp"
#include "../memory_block.hpp"
#include "../string/strings.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"
#include "fn.hpp"
#include "io.hpp"
#include "os/iosys.hpp"
#include "paths.hpp"
#include "stream.hpp"

#include "../attributes.hpp"
#include "../linux/process/signals.hpp"

namespace micron
{
namespace io
{

extern "C" [[gnu::used, gnu::retain]] inline void
__boot_io_sigpipe(void)
{
  micron::ignore(micron::signal::pipe);
}

inline void gconstructor_
__micron_io_ignore_sigpipe(void)
{
  __boot_io_sigpipe();
}

enum class pipe_end_t : i32 { reader = 0, writer = 1 };

struct pipe_result_t {
  bool ok;
  usize bytes;
  bool eof;

  explicit
  operator bool() const noexcept
  {
    return ok;
  }
};

namespace __pipe
{
inline max_t
read_some(int fd, byte *dst, usize len)
{
  max_t n;
  do {
    n = posix::read(fd, dst, len);
  } while ( n == -error::interrupted );
  return n;
}

inline max_t
write_all(int fd, const byte *src, usize len)
{
  usize done = 0;
  while ( done < len ) {
    const max_t n = posix::write(fd, src + done, len - done);
    if ( n == -error::interrupted ) continue;
    if ( n <= 0 ) return done ? static_cast<max_t>(done) : (n < 0 ? n : -error::io_error);
    done += static_cast<usize>(n);
  }
  return static_cast<max_t>(done);
}

inline pipe_result_t
read_all(int fd, byte *dst, usize len)
{
  usize done = 0;
  while ( done < len ) {
    const max_t n = read_some(fd, dst + done, len - done);
    if ( n < 0 ) return { false, done, false };
    if ( n == 0 ) return { true, done, true };
    done += static_cast<usize>(n);
  }
  return { true, done, false };
}

template<is_string T>
usize
read_string(int fd, T &out, usize chunk)
{
  using C = typename T::value_type;
  if ( !chunk ) chunk = 4096u;
  if ( chunk > __SIZE_MAX__ - micron::page_size - sizeof(C) ) return 0;
  micron::buffer win(chunk + sizeof(C) - 1);
  usize tail = 0, total = 0;
  for ( ;; ) {
    usize want = chunk;
    if constexpr ( !requires(T t, usize n) { t.reserve(n); } ) {
      if ( out.size() + 1 >= out.max_size() ) break;
      const usize left = (out.max_size() - 1 - out.size()) * sizeof(C) - tail;
      if ( want > left ) want = left;
    }
    const max_t n = read_some(fd, win.begin() + tail, want);
    if ( n <= 0 ) break;
    total += static_cast<usize>(n);
    const usize have = tail + static_cast<usize>(n);
    const usize count = have / sizeof(C);
    if ( count ) out.append(reinterpret_cast<const C *>(win.begin()), count);
    tail = have % sizeof(C);
    if ( tail ) micron::memmove(win.begin(), win.begin() + have - tail, tail);
  }
  return total;
}

inline micron::buffer
read_buffer(int fd, usize hint)
{
  micron::buffer out(hint);
  const max_t n = hint ? read_some(fd, out.begin(), hint) : 0;
  const usize used = n > 0 ? static_cast<usize>(n) : 0;
  if ( used < out.size() ) micron::memset(out.begin() + used, static_cast<byte>(0), out.size() - used);
  return out;
}

};      // namespace __pipe

class upipe
{
  friend struct pipe_pair_t;
  static constexpr int __r = static_cast<int>(pipe_end_t::reader);
  static constexpr int __w = static_cast<int>(pipe_end_t::writer);

  bool __r_open;
  bool __w_open;

  static i32
  _set_nonblock(int fd, bool on)
  {
    i32 flags = posix::fcntl(fd, posix::f_getfl, 0);
    if ( flags < 0 ) return flags;
    if ( on )
      flags |= posix::o_nonblock;
    else
      flags &= ~posix::o_nonblock;
    return posix::fcntl(fd, posix::f_setfl, flags);
  }

  static i32
  _set_cloexec(int fd, bool on)
  {
    i32 flags = posix::fcntl(fd, posix::f_getfd, 0);
    if ( flags < 0 ) return flags;
    if ( on )
      flags |= posix::fd_cloexec;
    else
      flags &= ~posix::fd_cloexec;
    return posix::fcntl(fd, posix::f_setfd, flags);
  }

public:
  int fd[2] = { -1, -1 };      // init so a missed open failure degrades safely (never close a garbage fd)

  enum class utype { upipe_reader = 0, upipe_writer = 1 };

  utype tp;

  ~upipe()
  {
    if ( __r_open ) {
      posix::close(fd[__r]);
      __r_open = false;
    }
    if ( __w_open ) {
      posix::close(fd[__w]);
      __w_open = false;
    }
  }

  upipe() : __r_open(true), __w_open(true), tp(utype::upipe_writer)
  {
    if ( posix::pipe(fd) < 0 ) exc<except::io_error>("micron::upipe failed to open pipe");
  }

  explicit upipe(utype t) : __r_open(true), __w_open(true), tp(t)
  {
    if ( posix::pipe(fd) < 0 ) exc<except::io_error>("micron::upipe failed to open pipe");
  }

  explicit upipe(bool cloexec) : __r_open(true), __w_open(true), tp(utype::upipe_writer)
  {
    i32 flags = cloexec ? posix::o_cloexec : 0;
    if ( posix::pipe2(fd, flags) < 0 ) exc<except::io_error>("micron::upipe(pipe2) failed to open pipe");
  }

  upipe(const upipe &) = delete;

  upipe(upipe &&o) noexcept : __r_open(o.__r_open), __w_open(o.__w_open), tp(o.tp)
  {
    fd[__r] = o.fd[__r];
    fd[__w] = o.fd[__w];
    o.__r_open = false;
    o.__w_open = false;
    o.fd[__r] = -1;
    o.fd[__w] = -1;
  }

  upipe &operator=(const upipe &) = delete;

  upipe &
  operator=(upipe &&o) noexcept
  {
    if ( this == &o ) return *this;
    if ( __r_open ) posix::close(fd[__r]);
    if ( __w_open ) posix::close(fd[__w]);
    fd[__r] = o.fd[__r];
    fd[__w] = o.fd[__w];
    __r_open = o.__r_open;
    __w_open = o.__w_open;
    tp = o.tp;
    o.__r_open = false;
    o.__w_open = false;
    o.fd[__r] = -1;
    o.fd[__w] = -1;
    return *this;
  }

  void
  make_reader() noexcept
  {
    tp = utype::upipe_reader;
  }

  void
  make_writer() noexcept
  {
    tp = utype::upipe_writer;
  }

  void
  close_read()
  {
    if ( __r_open ) {
      posix::close(fd[__r]);
      fd[__r] = -1;
      __r_open = false;
    }
  }

  void
  close_write()
  {
    if ( __w_open ) {
      posix::close(fd[__w]);
      fd[__w] = -1;
      __w_open = false;
    }
  }

  bool
  read_open() const noexcept
  {
    return __r_open;
  }

  bool
  write_open() const noexcept
  {
    return __w_open;
  }

  bool
  both_open() const noexcept
  {
    return __r_open && __w_open;
  }

  int
  read_fd() const noexcept
  {
    return fd[__r];
  }

  int
  write_fd() const noexcept
  {
    return fd[__w];
  }

  const int *
  get() const noexcept
  {
    return fd;
  }

  i32
  set_read_nonblocking(bool on = true)
  {
    return __r_open ? _set_nonblock(fd[__r], on) : -error::bad_file_number;
  }

  i32
  set_write_nonblocking(bool on = true)
  {
    return __w_open ? _set_nonblock(fd[__w], on) : -error::bad_file_number;
  }

  i32
  set_nonblocking(bool on = true)
  {
    i32 r = set_read_nonblocking(on);
    i32 w = set_write_nonblocking(on);
    return (r < 0) ? r : w;
  }

  i32
  set_read_cloexec(bool on = true)
  {
    return __r_open ? _set_cloexec(fd[__r], on) : -error::bad_file_number;
  }

  i32
  set_write_cloexec(bool on = true)
  {
    return __w_open ? _set_cloexec(fd[__w], on) : -error::bad_file_number;
  }

  i32
  set_cloexec(bool on = true)
  {
    i32 r = set_read_cloexec(on);
    i32 w = set_write_cloexec(on);
    return (r < 0) ? r : w;
  }

  i32
  capacity() const
  {
    int target = __w_open ? fd[__w] : (__r_open ? fd[__r] : -1);
    if ( target < 0 ) return -error::bad_file_number;
    return posix::fcntl(target, posix::f_getpipe_sz);
  }

  i32
  set_capacity(i32 new_size)
  {
    int target = __w_open ? fd[__w] : (__r_open ? fd[__r] : -1);
    if ( target < 0 ) return -error::bad_file_number;
    return posix::fcntl(target, posix::f_setpipe_sz, new_size);
  }

  i32
  dup_write_to(int newfd)
  {
    if ( !__w_open ) return -error::bad_file_number;
    return posix::dup2(fd[__w], newfd);
  }

  i32
  dup_read_to(int newfd)
  {
    if ( !__r_open ) return -error::bad_file_number;
    return posix::dup2(fd[__r], newfd);
  }

  pipe_result_t
  write_bytes(const byte *src, usize len)
  {
    if ( !__w_open ) return { false, 0, false };
    max_t n = __pipe::write_all(fd[__w], src, len);
    if ( n < 0 ) return { false, 0, false };
    return { static_cast<usize>(n) == len, static_cast<usize>(n), false };
  }

  pipe_result_t
  read_bytes(byte *dst, usize len)
  {
    if ( !__r_open ) return { false, 0, false };
    return __pipe::read_all(fd[__r], dst, len);
  }

  bool
  peek(byte &out)
  {
    if ( !__r_open ) return false;
    // A pipe has no MSG_PEEK. Duplicate the first byte into a private
    // pipe so subsequent reads and splice see the same data.
    int tmp[2];
    if ( posix::pipe2(tmp, posix::o_cloexec) < 0 ) return false;
    const i32 flags = posix::fcntl(fd[__r], posix::f_getfl);
    const u32 splice_flags = flags & posix::o_nonblock ? posix::splice_f_nonblock : 0;
    max_t n;
    do {
      n = posix::tee(fd[__r], tmp[1], 1, splice_flags);
    } while ( n == -error::interrupted );
    if ( n == 1 ) n = __pipe::read_some(tmp[0], &out, 1);
    posix::close(tmp[0]);
    posix::close(tmp[1]);
    return n == 1;
  }

  template<is_string T>
  pipe_result_t
  write(const T &t)
  {
    return write_bytes(reinterpret_cast<const byte *>(t.c_str()), t.size() * sizeof(typename T::value_type));
  }

  template<is_string T>
  pipe_result_t
  read(T &t)
  {
    if ( t.size() == 0 ) return { true, 0, false };
    return read_bytes(reinterpret_cast<byte *>(t.data()), t.size() * sizeof(typename T::value_type));
  }

  template<is_string T>
  usize
  read_all(T &t, usize chunk_sz = 4096u)
  {
    return __r_open ? __pipe::read_string(fd[__r], t, chunk_sz) : 0;
  }

  template<typename T>
    requires(is_contiguous_container<T> && !is_string<T> && micron::is_trivially_copyable_v<typename T::value_type>)
  void
  operator()(T &t)
  {
    operator()(reinterpret_cast<byte *>(t.data()), t.size() * sizeof(typename T::value_type));
  }

  void
  operator()(byte *t, usize sz)
  {
    if ( tp == utype::upipe_reader )
      (void)read_bytes(t, sz);
    else
      (void)write_bytes(t, sz);
  }

  template<is_string T>
  void
  operator()(T &t)
  {
    if ( tp == utype::upipe_reader )
      (void)read(t);
    else
      (void)write(t);
  }

  template<int SZ, int CK, bool IS>
  upipe &
  operator<<(io::stream<SZ, CK, IS> &s)
  {
    if ( !__w_open || s.empty() ) return *this;
    (void)s.drain_to(fd_t{ fd[__w] });
    return *this;
  }

  template<int SZ, int CK, bool IS>
  upipe &
  operator>>(io::stream<SZ, CK, IS> &s)
  {
    if ( !__r_open ) return *this;
    usize cap = s.max_size() - static_cast<usize>(s.size());
    if ( cap == 0 ) return *this;
    micron::buffer win(cap);
    max_t n = __pipe::read_some(fd[__r], win.begin(), cap);
    if ( n > 0 ) s.append(win.begin(), static_cast<usize>(n));
    return *this;
  }

  template<int SZ, int CK, bool IS>
  usize
  drain_to_stream(io::stream<SZ, CK, IS> &s)
  {
    if ( !__r_open ) return 0;
    usize total = 0;
    micron::buffer win(static_cast<usize>(SZ));
    for ( ;; ) {
      usize avail = s.max_size() - static_cast<usize>(s.size());
      if ( avail == 0 ) break;
      usize chunk = static_cast<usize>(SZ) < avail ? static_cast<usize>(SZ) : avail;
      max_t n = __pipe::read_some(fd[__r], win.begin(), chunk);
      if ( n <= 0 ) break;
      s.append(win.begin(), static_cast<usize>(n));
      total += static_cast<usize>(n);
    }
    return total;
  }

  max_t
  splice_to(int out_fd, usize len, bool more = false)
  {
    if ( !__r_open ) return -error::bad_file_number;
    u32 flags = more ? posix::splice_f_more | posix::splice_f_move : posix::splice_f_move;
    return posix::splice(fd[__r], nullptr, out_fd, nullptr, len, flags);
  }

  template<__stream_file F>
  max_t
  splice_to(const F &out, usize len, bool more = false)
  {
    const max_t n = splice_to(out.fd().fd, len, more);
    if ( n > 0 ) out.invalidate_stat();
    return n;
  }

  max_t
  splice_from(int in_fd, usize len, bool more = false)
  {
    if ( !__w_open ) return -error::bad_file_number;
    u32 flags = more ? posix::splice_f_more | posix::splice_f_move : posix::splice_f_move;
    return posix::splice(in_fd, nullptr, fd[__w], nullptr, len, flags);
  }

  max_t
  splice_to_pipe(upipe &dst, usize len)
  {
    if ( !__r_open || !dst.__w_open ) return -error::bad_file_number;
    return splice_to(dst.fd[__w], len);
  }

  max_t
  tee_to(upipe &dst, usize len, bool nonblock = false)
  {
    if ( !__r_open || !dst.__w_open ) return -error::bad_file_number;
    u32 flags = nonblock ? posix::splice_f_nonblock : 0u;
    return posix::tee(fd[__r], dst.fd[__w], len, flags);
  }

  max_t
  sendfile_from(int in_fd, usize count, posix::off64_t *offset = nullptr)
  {
    if ( !__w_open ) return -error::bad_file_number;
    return posix::sendfile(fd[__w], in_fd, offset, count);      // off64_t* + sendfile64 on ILP32
  }

  micron::buffer
  read_buffer(usize hint = 65536u)
  {
    return __pipe::read_buffer(fd[__r], hint);
  }

  pipe_result_t
  write_buffer(const micron::buffer &buf)
  {
    return write_bytes(buf.begin(), buf.size());
  }

  template<chunk_fn Fn>
  max_t
  each_chunk(Fn &&fn, usize chunk_sz = 4096u)
  {
    if ( !__r_open ) return -error::bad_file_number;
    if ( !chunk_sz ) chunk_sz = 4096u;
    micron::buffer win(chunk_sz);
    max_t total = 0;
    for ( ;; ) {
      max_t n = __pipe::read_some(fd[__r], win.begin(), chunk_sz);
      if ( n < 0 ) [[unlikely]] {
        if ( -n == error::interrupted ) continue;
        if ( -n == error::try_again ) break;      // nonblock: drained
        return total ? total : n;
      }
      if ( n == 0 ) break;      // EOF: all writers closed
      fn(static_cast<const byte *>(win.begin()), static_cast<usize>(n));
      total += n;
    }
    return total;
  }

  // producer loop: fn fills dst (<= cap) and returns bytes produced; 0 ends. a
  // blocking write end blocks while the pipe is full; a nonblocking one surfaces the
  // partial total. producer overrun (n > cap) is -EINVAL
  template<producer_fn Fn>
  max_t
  write_with(Fn &&fn, usize chunk_sz = 4096u)
  {
    if ( !__w_open ) return -error::bad_file_number;
    if ( !chunk_sz ) chunk_sz = 4096u;
    micron::buffer win(chunk_sz);
    max_t total = 0;
    for ( ;; ) {
      usize n = fn(win.begin(), chunk_sz);
      if ( n == 0 ) break;
      if ( n > chunk_sz ) [[unlikely]]
        return -error::invalid_arg;
      max_t w = __pipe::write_all(fd[__w], win.begin(), n);
      if ( w < 0 ) [[unlikely]]
        return total ? total : w;
      total += w;
      if ( static_cast<usize>(w) < n ) break;      // short write: stop
    }
    return total;
  }
};

class npipe
{
  micron::string pipe_name;
  int _fd;
  bool _open;
  bool _owns_file;
  u64 _dev = 0, _ino = 0;

  static constexpr usize _chunk = 4096u;

  void
  __unlink_owned() noexcept
  {
    if ( !_owns_file ) return;
    posix::stat_t st{};
    if ( posix::__impl::__lstat(pipe_name.c_str(), st) && posix::__impl::stat_is_fifo(st) && st.st_dev == _dev && st.st_ino == _ino )
      posix::unlink(pipe_name.c_str());
    _owns_file = false;
  }

public:
  ~npipe()
  {
    __unlink_owned();
    close();
  }

  npipe(const micron::string &str, int perms = 0666) : pipe_name(str), _fd(-1), _open(false), _owns_file(true)
  {
    if ( micron::mkfifo(pipe_name.c_str(), static_cast<posix::mode_t>(perms)) < 0 )
      exc<except::io_error>("micron::npipe(mkfifo) failed to create pipe (EEXIST = path already exists)");
    posix::stat_t st{};
    if ( !posix::__impl::__lstat(pipe_name.c_str(), st) || !posix::__impl::stat_is_fifo(st) )
      exc<except::io_error>("micron::npipe failed to identify created FIFO");
    _dev = st.st_dev;
    _ino = st.st_ino;
    _fd = static_cast<int>(posix::open(pipe_name.c_str(), posix::o_rdwr));
    if ( _fd < 0 ) {
      __unlink_owned();
      exc<except::io_error>("micron::npipe(open) failed to open pipe file");
    }
    _open = true;
  }

  npipe(const micron::string &str, bool /*open_existing*/, int flags = posix::o_rdwr)
      : pipe_name(str), _fd(-1), _open(false), _owns_file(false)
  {
    _fd = static_cast<int>(posix::open(pipe_name.c_str(), flags));
    if ( _fd < 0 ) exc<except::io_error>("micron::npipe(open existing) failed to open pipe file");
    _open = true;
  }

  npipe(const npipe &o) = delete;      // owns fd + FIFO path -> move-only (copy double-closed / double-unlinked)

  npipe(npipe &&o) noexcept
      : pipe_name(micron::move(o.pipe_name)), _fd(o._fd), _open(o._open), _owns_file(o._owns_file), _dev(o._dev), _ino(o._ino)
  {
    o._fd = -1;
    o._open = false;
    o._owns_file = false;
  }

  npipe &operator=(const npipe &) = delete;

  npipe &
  operator=(npipe &&o) noexcept
  {
    if ( this == &o ) return *this;
    __unlink_owned();
    close();
    pipe_name = micron::move(o.pipe_name);
    _fd = o._fd;
    _open = o._open;
    _owns_file = o._owns_file;
    _dev = o._dev;
    _ino = o._ino;
    o._fd = -1;
    o._open = false;
    o._owns_file = false;
    return *this;
  }

  bool
  valid() const noexcept
  {
    return _open && _fd >= 0;
  }

  int
  get() const noexcept
  {
    return _fd;
  }

  const micron::string &
  path() const noexcept
  {
    return pipe_name;
  }

  void
  close()
  {
    if ( _open ) {
      posix::close(_fd);
      _fd = -1;
      _open = false;
    }
  }

  void
  unlink()
  {
    if ( _owns_file ) return __unlink_owned();
    if ( !pipe_name.empty() ) posix::unlink(pipe_name.c_str());
  }

  void
  reopen(int flags = posix::o_rdwr)
  {
    const int next = static_cast<int>(posix::open(pipe_name.c_str(), flags));
    if ( next < 0 ) exc<except::io_error>("micron::npipe::reopen failed");
    close();
    _fd = next;
    _open = true;
  }

  i32
  set_nonblocking(bool on = true)
  {
    if ( !valid() ) return -error::bad_file_number;
    i32 flags = posix::fcntl(_fd, posix::f_getfl, 0);
    if ( flags < 0 ) return flags;
    if ( on )
      flags |= posix::o_nonblock;
    else
      flags &= ~posix::o_nonblock;
    return posix::fcntl(_fd, posix::f_setfl, flags);
  }

  i32
  set_cloexec(bool on = true)
  {
    if ( !valid() ) return -error::bad_file_number;
    i32 flags = posix::fcntl(_fd, posix::f_getfd, 0);
    if ( flags < 0 ) return flags;
    if ( on )
      flags |= posix::fd_cloexec;
    else
      flags &= ~posix::fd_cloexec;
    return posix::fcntl(_fd, posix::f_setfd, flags);
  }

  bool
  is_fifo() const
  {
    return valid() && posix::is_fifo(_fd);
  }

  posix::off_t
  size() const
  {
    if ( !valid() ) return -error::bad_file_number;
    return posix::get_size(_fd);
  }

  posix::mode_t
  permissions() const
  {
    if ( !valid() ) return 0;
    return posix::get_permissions(_fd);
  }

  i32
  chmod(posix::mode_t mode)
  {
    if ( pipe_name.empty() ) return -error::invalid_arg;
    return posix::chmod(pipe_name.c_str(), mode);
  }

  bool
  readable() const
  {
    return valid() && posix::is_readable(pipe_name.c_str());
  }

  bool
  writable() const
  {
    return valid() && posix::is_writable(pipe_name.c_str());
  }

  bool
  accessible() const
  {
    return valid() && posix::exists(pipe_name.c_str());
  }

  pipe_result_t
  write(const byte *src, usize len)
  {
    if ( !valid() ) return { false, 0, false };
    max_t n = __pipe::write_all(_fd, src, len);
    if ( n < 0 ) return { false, 0, false };
    return { static_cast<usize>(n) == len, static_cast<usize>(n), false };
  }

  pipe_result_t
  read(byte *dst, usize len)
  {
    if ( !valid() ) return { false, 0, false };
    return __pipe::read_all(_fd, dst, len);
  }

  template<typename T>
    requires(is_contiguous_container<T> && !is_string<T> && !micron::same_as<T, micron::buffer>
             && micron::is_trivially_copyable_v<typename T::value_type>)
  void
  write(T &t)
  {
    if ( !valid() ) return;
    __pipe::write_all(_fd, reinterpret_cast<const byte *>(t.data()), t.size() * sizeof(typename T::value_type));
  }

  template<is_string T>
  void
  write(const T &t)
  {
    if ( !valid() ) return;
    __pipe::write_all(_fd, reinterpret_cast<const byte *>(t.c_str()), t.size() * sizeof(typename T::value_type));
  }

  template<typename T>
    requires(is_contiguous_container<T> && !is_string<T> && micron::is_trivially_copyable_v<typename T::value_type>)
  void
  read(T &t)
  {
    if ( !valid() || t.size() == 0 ) return;
    __pipe::read_all(_fd, reinterpret_cast<byte *>(t.data()), t.size() * sizeof(typename T::value_type));
  }

  template<is_string T>
  void
  read(T &t)
  {
    if ( !valid() || t.size() == 0 ) return;
    __pipe::read_all(_fd, reinterpret_cast<byte *>(t.data()), t.size() * sizeof(typename T::value_type));
  }

  template<is_string T>
  usize
  read_all(T &t, usize chunk_sz = _chunk)
  {
    return valid() ? __pipe::read_string(_fd, t, chunk_sz) : 0;
  }

  pipe_result_t
  write(const micron::buffer &buf)
  {
    return write(buf.begin(), buf.size());
  }

  micron::buffer
  read_buffer(usize hint = 65536u)
  {
    return __pipe::read_buffer(_fd, hint);
  }

  // drain read loop
  template<chunk_fn Fn>
  max_t
  each_chunk(Fn &&fn, usize chunk_sz = 4096u)
  {
    if ( !valid() ) return -error::bad_file_number;
    if ( !chunk_sz ) chunk_sz = 4096u;
    micron::buffer win(chunk_sz);
    max_t total = 0;
    for ( ;; ) {
      max_t n = __pipe::read_some(_fd, win.begin(), chunk_sz);
      if ( n < 0 ) [[unlikely]] {
        if ( -n == error::interrupted ) continue;
        if ( -n == error::try_again ) break;
        return total ? total : n;
      }
      if ( n == 0 ) break;
      fn(static_cast<const byte *>(win.begin()), static_cast<usize>(n));
      total += n;
    }
    return total;
  }

  // producer loop: same policy as upipe::write_with
  template<producer_fn Fn>
  max_t
  write_with(Fn &&fn, usize chunk_sz = 4096u)
  {
    if ( !valid() ) return -error::bad_file_number;
    if ( !chunk_sz ) chunk_sz = 4096u;
    micron::buffer win(chunk_sz);
    max_t total = 0;
    for ( ;; ) {
      usize n = fn(win.begin(), chunk_sz);
      if ( n == 0 ) break;
      if ( n > chunk_sz ) [[unlikely]]
        return -error::invalid_arg;
      max_t w = __pipe::write_all(_fd, win.begin(), n);
      if ( w < 0 ) [[unlikely]]
        return total ? total : w;
      total += w;
      if ( static_cast<usize>(w) < n ) break;
    }
    return total;
  }

  template<is_string T>
  npipe &
  operator<<(const T &t)
  {
    write(t);
    return *this;
  }

  template<is_string T>
  npipe &
  operator>>(T &t)
  {
    read_all(t);
    return *this;
  }

  template<int SZ, int CK, bool IS>
  npipe &
  operator<<(io::stream<SZ, CK, IS> &s)
  {
    if ( !valid() || s.empty() ) return *this;
    (void)s.drain_to(fd_t{ _fd });
    return *this;
  }

  template<int SZ, int CK, bool IS>
  npipe &
  operator>>(io::stream<SZ, CK, IS> &s)
  {
    if ( !valid() ) return *this;
    usize avail = s.max_size() - static_cast<usize>(s.size());
    if ( avail == 0 ) return *this;
    micron::buffer win(avail);
    max_t n = __pipe::read_some(_fd, win.begin(), avail);
    if ( n > 0 ) s.append(win.begin(), static_cast<usize>(n));
    return *this;
  }

  max_t
  splice_to(int out_fd, usize len)
  {
    if ( !valid() ) return -error::bad_file_number;
    return posix::splice(_fd, nullptr, out_fd, nullptr, len, posix::splice_f_move);
  }

  template<__stream_file F>
  max_t
  splice_to(const F &out, usize len)
  {
    const max_t n = splice_to(out.fd().fd, len);
    if ( n > 0 ) out.invalidate_stat();
    return n;
  }

  max_t
  splice_from(int in_fd, usize len)
  {
    if ( !valid() ) return -error::bad_file_number;
    return posix::splice(in_fd, nullptr, _fd, nullptr, len, posix::splice_f_move);
  }

  max_t
  splice_to_pipe(npipe &dst, usize len)
  {
    return splice_to(dst._fd, len);
  }
};

struct pipe_pair_t {
  upipe p2c;
  upipe c2p;

  pipe_pair_t() : p2c(upipe::utype::upipe_writer), c2p(upipe::utype::upipe_reader) { }

  void
  parent_side()
  {
    p2c.close_read();
    c2p.close_write();
  }

  void
  child_side(bool redirect_stdio = false)
  {
    p2c.close_write();
    c2p.close_read();
    if ( redirect_stdio ) {
      // pipe() can allocate stdin or stdout if either was closed on entry.
      // Release a matching descriptor without closing its new stdio binding.
      if ( p2c.dup_read_to(0) < 0 ) exc<except::io_error>("pipe_pair_t: stdin redirection failed");
      if ( p2c.read_fd() == 0 ) {
        p2c.__r_open = false;
        p2c.fd[0] = -1;
      } else {
        p2c.close_read();
      }
      if ( c2p.dup_write_to(1) < 0 ) exc<except::io_error>("pipe_pair_t: stdout redirection failed");
      if ( c2p.write_fd() == 1 ) {
        c2p.__w_open = false;
        c2p.fd[1] = -1;
      } else {
        c2p.close_write();
      }
    }
  }
};

inline pipe_pair_t
make_pipe_pair()
{
  return pipe_pair_t{};
}

inline npipe
open_npipe_write(const micron::string &name)
{
  return npipe(name, true, posix::o_wronly | posix::o_nonblock);
}

inline npipe
open_npipe_read(const micron::string &name)
{
  return npipe(name, true, posix::o_rdonly);
}

};      // namespace io
};      // namespace micron
