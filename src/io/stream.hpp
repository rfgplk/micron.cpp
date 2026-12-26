//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../algorithm/memory.hpp"
#include "../concepts.hpp"
#include "../except.hpp"
#include "../memory_block.hpp"
#include "../pointer.hpp"
#include "../types.hpp"

#include "__lines.hpp"
#include "os/iosys.hpp"

namespace micron
{
namespace io
{

constexpr int __buffer_size = 32768;
constexpr int __buffer_packet = 4096;

template<typename Fn>
concept intercept_fn = requires(Fn fn, byte *data, usize sz) { fn(data, sz); };

// encoders receive the destination capacity (dst_cap) so they cannot overrun the scratch buffer
template<typename Fn>
concept encode_fn = requires(Fn fn, byte *dst, usize dst_cap, const byte *src, usize len) {
  { fn(dst, dst_cap, src, len) } -> same_as<usize>;
};

template<typename C>
concept byte_container = requires(C c) {
  { c.begin() } -> convertible_to<const byte *>;
  { c.size() } -> convertible_to<usize>;
  typename C::value_type;
};

template<typename T>
concept __stream_file = requires(const T &f) {
  { f.fd() } -> same_as<fd_t>;
  f.invalidate_stat();
};

struct stream_result_t {
  bool ok;
  usize written;

  explicit
  operator bool() const noexcept
  {
    return ok;
  }
};

struct __intercept_holder {
  void (*fn)(void *ctx, byte *data, usize sz) = nullptr;
  void (*destroy)(void *ctx) = nullptr;
  void (*relocate)(void *dst, void *src) = nullptr;      // move-construct closure at dst from src, then destroy src
  alignas(16) byte ctx[64] = {};                         // up to 64 bytes of closure

  bool
  valid() const noexcept
  {
    return fn != nullptr;
  }

  void
  call(byte *data, usize sz) const
  {
    if ( fn ) fn(const_cast<void *>(static_cast<const void *>(ctx)), data, sz);
  }

  void
  reset()
  {
    if ( destroy ) destroy(ctx);
    fn = nullptr;
    destroy = nullptr;
    relocate = nullptr;
    micron::zero(ctx);
  }

  template<intercept_fn Fn>
  void
  set(Fn &&f)
  {
    using F = micron::decay_t<Fn>;
    static_assert(sizeof(F) <= sizeof(ctx) && alignof(F) <= 16, "stream intercept closure does not fit inline storage.");
    reset();
    ::new (static_cast<void *>(ctx)) F(micron::forward<Fn>(f));
    fn = [](void *p, byte *data, usize sz) { (*static_cast<F *>(p))(data, sz); };
    destroy = [](void *p) { static_cast<F *>(p)->~F(); };
    relocate = [](void *dst, void *src) {
      F *s = static_cast<F *>(src);
      ::new (dst) F(micron::move(*s));
      s->~F();
    };
  }

  void
  move_from(__intercept_holder &o) noexcept
  {
    reset();      // destroy our own closure first
    if ( o.relocate ) o.relocate(ctx, o.ctx);
    fn = o.fn;
    destroy = o.destroy;
    relocate = o.relocate;
    o.fn = nullptr;
    o.destroy = nullptr;
    o.relocate = nullptr;
    micron::zero(o.ctx);
  }
};

// inline stream storage. presents the same surface to stream that micron::pointer<micron::buffer>
// does, but the bytes live inside the object instead of on the heap.
//
// NOTE: this is what lets a stream be a static. the two std streams need exactly that: they are the
// process's first buffered output and constructing them must not reach for the allocator, because
// the allocator's cold path is an arena build (a va reservation and several mappings) that a
// program which only ever prints has no other reason to pay for
template<int __sz> class __inline_block
{
  alignas(64) byte __data[__sz]{};

public:
  constexpr __inline_block() noexcept = default;

  // matches the pointer<buffer>(__sz) form so stream's ctor is spelled the same either way
  constexpr explicit __inline_block(int) noexcept { }

  byte *
  begin() noexcept
  {
    return __data;
  }

  const byte *
  begin() const noexcept
  {
    return __data;
  }

  byte *
  end() noexcept
  {
    return __data + __sz;
  }

  const byte *
  end() const noexcept
  {
    return __data + __sz;
  }

  usize
  size() const noexcept
  {
    return static_cast<usize>(__sz);
  }

  usize
  max_size() const noexcept
  {
    return static_cast<usize>(__sz);
  }

  byte *
  at_pointer(usize n) noexcept
  {
    return __data + n;
  }

  byte &
  operator[](usize n) noexcept
  {
    return __data[n];
  }

  const byte &
  operator[](usize n) const noexcept
  {
    return __data[n];
  }

  // stream reaches its buffer through -> and *, so stand in for the pointer at both
  __inline_block *
  operator->() noexcept
  {
    return this;
  }

  const __inline_block *
  operator->() const noexcept
  {
    return this;
  }

  __inline_block &
  operator*() noexcept
  {
    return *this;
  }

  const __inline_block &
  operator*() const noexcept
  {
    return *this;
  }
};

template<int __sz = __buffer_size, int __chnk = __buffer_packet, bool __inline_store = false> class stream
{
  static_assert(__sz > 0 && __chnk > 0);
  max_t __size;
  micron::conditional_t<__inline_store, __inline_block<__sz>, micron::pointer<micron::buffer>> __buffer;
  __intercept_holder __hook;

  void
  __check_fd(const fd_t &fd, const char *where) const
  {
    if ( fd.has_error() || fd.closed() ) exc<except::io_error>(where);
  }

  void
  __intercept()
  {
    if ( __hook.valid() ) __hook.call(__buffer->begin(), static_cast<usize>(__size));
  }

  usize
  __raw_append(const byte *src, usize len)
  {
    usize avail = static_cast<usize>(__sz) - static_cast<usize>(__size);
    usize take = len < avail ? len : avail;
    if ( take ) micron::memmove(__buffer->begin() + __size, src, take);
    __size += static_cast<max_t>(take);
    return take;
  }

public:
  ~stream() { __hook.reset(); }

  constexpr stream() : __size(0), __buffer(__sz), __hook{} { }

  stream(const stream &) = delete;
  stream &operator=(const stream &) = delete;

  stream(stream &&o) noexcept : __size(o.__size), __buffer(micron::move(o.__buffer)), __hook{}
  {
    __hook.move_from(o.__hook);
    o.__size = 0;
  }

  stream &
  operator=(stream &&o) noexcept
  {
    if ( this == &o ) return *this;
    __size = o.__size;
    __buffer = micron::move(o.__buffer);
    __hook.move_from(o.__hook);
    o.__size = 0;
    return *this;
  }

  template<intercept_fn Fn>
  void
  set_intercept(Fn &&fn)
  {
    __hook.set(micron::forward<Fn>(fn));
  }

  void
  clear_intercept() noexcept
  {
    __hook.reset();
  }

  bool
  has_intercept() const noexcept
  {
    return __hook.valid();
  }

  void
  run_intercept()
  {
    if ( __size ) __intercept();
  }

  template<encode_fn Fn>
  usize
  encode(Fn &&fn, const byte *src, usize src_len)
  {

    micron::buffer tmp(__sz);
    usize out_len = fn(tmp.begin(), max_size(), src, src_len);
    if ( out_len > max_size() ) return 0;
    usize appended = __raw_append(tmp.begin(), out_len);
    if ( appended ) __intercept();
    return appended;
  }

  template<encode_fn Fn>
  usize
  encode(Fn &&fn, const byte *src, usize src_len, micron::buffer &scratch)
  {

    if ( scratch.size() < src_len ) exc<except::io_error>("micron::stream::encode() scratch buffer too small.");
    usize out_len = fn(scratch.begin(), scratch.size(), src, src_len);
    if ( out_len > scratch.size() ) return 0;
    usize appended = __raw_append(scratch.begin(), out_len);
    if ( appended ) __intercept();
    return appended;
  }

  template<encode_fn Fn, is_string T>
  usize
  encode(Fn &&fn, const T &in)
  {
    return encode(micron::move(fn), reinterpret_cast<const byte *>(in.c_str()), micron::string_len(in) * sizeof(typename T::value_type));
  }

  template<encode_fn Fn, is_container_or_string T>
    requires(!is_string<T>)
  usize
  encode(Fn &&fn, const T &in)
  {
    return encode(micron::move(fn), reinterpret_cast<const byte *>(in.begin()), in.size() * sizeof(typename T::value_type));
  }

  template<encode_fn Fn>
  usize
  encode_into(Fn &&fn, byte *dst, usize dst_cap) const
  {
    if ( __size == 0 ) return 0;
    const usize n = fn(dst, dst_cap, __buffer->begin(), static_cast<usize>(__size));
    return n <= dst_cap ? n : 0;
  }

  template<encode_fn Fn>
  usize
  encode_into(Fn &&fn, micron::buffer &dst) const
  {
    return encode_into(micron::move(fn), dst.begin(), dst.size());
  }

  template<encode_fn Fn>
  void
  encode_inplace(Fn &&fn)
  {
    if ( __size == 0 ) return;
    micron::buffer tmp(static_cast<usize>(__size));
    const usize cap = static_cast<usize>(__size);
    usize out_len = fn(tmp.begin(), cap, __buffer->begin(), cap);
    if ( out_len > cap ) return;
    micron::memcpy(__buffer->begin(), tmp.begin(), out_len);
    __size = static_cast<max_t>(out_len);
    __intercept();
  }

  stream &
  operator<<(const char *str)
  {
    if ( !str ) exc<except::io_error>("io::stream: null string");
    __raw_append(reinterpret_cast<const byte *>(str), micron::strlen(str));
    __intercept();
    return *this;
  }

  stream &
  operator<<(micron::string &&in)
  {
    return operator<<(static_cast<const micron::string &>(in));
  }

  template<is_string T>
  stream &
  operator<<(const T &in)
  {
    if ( in.empty() ) exc<except::io_error>("io::stream operator<<: input string is empty.");
    __raw_append(reinterpret_cast<const byte *>(in.c_str()), in.size() * sizeof(typename T::value_type));
    __intercept();
    return *this;
  }

  template<is_container_or_string T>
    requires(!is_string<T>)
  stream &
  operator<<(const T &in)
  {
    if ( in.empty() ) exc<except::io_error>("io::stream operator<<: input container is empty.");
    __raw_append(reinterpret_cast<const byte *>(in.begin()), in.size() * sizeof(typename T::value_type));
    __intercept();
    return *this;
  }

  max_t
  fill_from(const fd_t &in)
  {
    if ( !in.open() ) return -error::bad_file_number;
    const max_t before = __size;
    while ( static_cast<usize>(__size) < max_size() ) {
      const usize avail = max_size() - static_cast<usize>(__size);
      const usize chunk = chunk_size() < avail ? chunk_size() : avail;
      const max_t n = posix::read(in.fd, data() + __size, chunk);
      if ( n == -error::interrupted ) continue;
      if ( n < 0 && before == __size ) return n;
      if ( n <= 0 ) break;
      __size += n;
    }
    if ( __size > before ) __intercept();
    return __size - before;
  }

  stream &
  operator<<(const fd_t &in)
  {
    __check_fd(in, "io::stream operator<<: fd_t is closed or has an error");
    (void)fill_from(in);
    return *this;
  }

  stream &
  append(const byte *src, usize len)
  {
    __raw_append(src, len);
    __intercept();
    return *this;
  }

  template<typename T>
  stream &
  append(const T *ptr, usize count)
  {
    if ( count > __SIZE_MAX__ / sizeof(T) ) exc<except::io_error>("io::stream::append: byte count overflow.");
    __raw_append(reinterpret_cast<const byte *>(ptr), count * sizeof(T));
    __intercept();
    return *this;
  }

  template<typename T>
    requires(!micron::is_pointer_v<T> && !micron::is_array_v<T>)
  stream &
  append(const T &obj, usize count)
  {
    return append(micron::addressof(obj), count);
  }

  stream &
  append_byte(byte b)
  {
    if ( static_cast<usize>(__size) >= static_cast<usize>(__sz) ) exc<except::io_error>("io::stream::append_byte: buffer full.");
    (*__buffer)[static_cast<usize>(__size)] = b;
    ++__size;
    __intercept();
    return *this;
  }

  stream &
  operator>>(const fd_t &out)
  {
    __check_fd(out, "io::stream operator>>: fd_t is closed or has an error");
    if ( drain_to(out) < 0 || !empty() ) exc<except::io_error>("io::stream operator>>: write failed.");
    return *this;
  }

  template<__stream_file F>
  max_t
  drain_to(const F &out) noexcept
  {
    const max_t n = drain_to(out.fd());
    if ( n > 0 ) out.invalidate_stat();
    return n;
  }

  template<__stream_file F>
  stream &
  operator>>(const F &out)
  {
    if ( drain_to(out) < 0 || !empty() ) exc<except::io_error>("io::stream operator>>: write failed.");
    return *this;
  }

  template<is_string T>
  stream &
  operator>>(T &out)
  {
    if ( __size == 0 ) return *this;
    dump(out);
    clear();
    return *this;
  }

  template<is_container_or_string T>
    requires(!is_string<T>)
  stream &
  operator>>(T &out)
  {
    if ( __size == 0 ) return *this;
    const byte *p = __buffer->begin();
    for ( max_t i = 0; i < __size; ++i ) out.push_back(static_cast<typename T::value_type>(p[i]));
    clear();
    return *this;
  }

  template<is_string T>
  void
  dump(T &out) const
  {
    if ( __size == 0 ) return;
    constexpr usize width = sizeof(typename T::value_type);
    if ( static_cast<usize>(__size) % width ) exc<except::io_error>("io::stream: incomplete string element");
    out.append(reinterpret_cast<const typename T::value_type *>(__buffer->begin()), static_cast<usize>(__size) / width);
  }

  void
  dump(micron::buffer &out) const
  {
    if ( __size == 0 ) return;
    if ( out.size() < static_cast<usize>(__size) ) out.resize(static_cast<usize>(__size));
    micron::memcpy(out.begin(), __buffer->begin(), static_cast<usize>(__size));
  }

  usize
  dump(byte *dst, usize dst_cap) const
  {
    usize copy = static_cast<usize>(__size) < dst_cap ? static_cast<usize>(__size) : dst_cap;
    micron::memcpy(dst, __buffer->begin(), copy);
    return copy;
  }

  template<is_string T>
  void
  dump_and_clear(T &out)
  {
    dump(out);
    clear();
  }

  void
  dump_and_clear(micron::buffer &out)
  {
    dump(out);
    clear();
  }

  // Only remove bytes acknowledged by the kernel. A short nonblocking write
  // leaves the unwritten suffix at the beginning for the next drain.
  void
  consume(usize n) noexcept
  {
    if ( n >= static_cast<usize>(__size) ) return rewind();
    if ( n == 0 ) return;
    __size -= static_cast<max_t>(n);
    micron::memmove(data(), data() + n, static_cast<usize>(__size));
  }

  max_t
  drain_to(const fd_t &out) noexcept
  {
    usize done = 0;
    const max_t rc = __write_buffer(out, done);
    consume(done);
    return done ? static_cast<max_t>(done) : rc;
  }

  stream_result_t
  flush_to(const fd_t &out)
  {
    usize done = 0;
    const max_t rc = __write_buffer(out, done);
    return { rc == 0, done };
  }

  template<__stream_file F>
  stream_result_t
  flush_to(const F &out)
  {
    const auto result = flush_to(out.fd());
    if ( result.written ) out.invalidate_stat();
    return result;
  }

private:
  max_t
  __write_buffer(const fd_t &out, usize &done) const noexcept
  {
    if ( !out.open() ) return -error::bad_file_number;
    while ( done < static_cast<usize>(__size) ) {
      const usize left = static_cast<usize>(__size) - done;
      const usize chunk = left < chunk_size() ? left : chunk_size();
      const max_t n = posix::write(out.fd, data() + done, chunk);
      if ( n == -error::interrupted ) continue;
      if ( n <= 0 ) return n < 0 ? n : -error::io_error;
      done += static_cast<usize>(n);
    }
    return 0;
  }

public:
  const byte *
  data() const noexcept
  {
    return __buffer->begin();
  }

  byte *
  data() noexcept
  {
    return __buffer->begin();
  }

  // left fold over the buffered bytes (in-memory, cannot fail)
  template<typename R, typename Fn>
    requires fn_fold<Fn, R, byte>
  R
  fold(R init, Fn &&fn) const
  {
    const byte *p = __buffer->begin();
    for ( max_t i = 0; i < __size; ++i ) init = fn(micron::move(init), p[i]);
    return init;
  }

  // visit each line of the buffered content
  template<typename Fn>
    requires micron::invocable<Fn, const micron::string &>
  usize
  each_line(Fn &&fn) const
  {
    if ( __size <= 0 ) return 0;
    return __split_lines_mem(__buffer->begin(), static_cast<usize>(__size), micron::forward<Fn>(fn));
  }

  max_t
  size() const noexcept
  {
    return __size;
  }

  max_t
  remaining() const noexcept
  {
    return __sz - __size;
  }

  usize
  max_size() const noexcept
  {
    return static_cast<usize>(__sz);
  }

  usize
  chunk_size() const noexcept
  {
    return static_cast<usize>(__chnk);
  }

  bool
  empty() const noexcept
  {
    return __size == 0;
  }

  bool
  full(usize extra = 0) const noexcept
  {
    return extra >= static_cast<usize>(remaining());
  }

  byte
  operator[](usize i) const
  {
    if ( i >= static_cast<usize>(__size) ) exc<except::runtime_error>("io::stream[]: index out of bounds.");
    return (*__buffer)[i];
  }

  byte &
  operator[](usize i)
  {
    if ( i >= static_cast<usize>(__size) ) exc<except::runtime_error>("io::stream[]: index out of bounds.");
    return (*__buffer)[i];
  }

  byte *
  begin() noexcept
  {
    return __buffer->begin();
  }

  byte *
  end() noexcept
  {
    return __buffer->begin() + __size;
  }

  const byte *
  begin() const noexcept
  {
    return __buffer->begin();
  }

  const byte *
  end() const noexcept
  {
    return __buffer->begin() + __size;
  }

  bool
  operator==(const stream &o) const noexcept
  {
    if ( __size != o.__size ) return false;
    const byte *a = __buffer->begin();
    const byte *b = o.__buffer->begin();
    for ( max_t i = 0; i < __size; ++i )
      if ( a[i] != b[i] ) return false;
    return true;
  }

  bool
  operator!=(const stream &o) const noexcept
  {
    return !(*this == o);
  }

  bool
  operator<(const stream &o) const noexcept
  {
    const byte *a = __buffer->begin();
    const byte *b = o.__buffer->begin();
    max_t n = __size < o.__size ? __size : o.__size;
    for ( max_t i = 0; i < n; ++i ) {
      if ( a[i] < b[i] ) return true;
      if ( a[i] > b[i] ) return false;
    }
    return __size < o.__size;
  }

  bool
  operator>(const stream &o) const noexcept
  {
    return o < *this;
  }

  bool
  operator<=(const stream &o) const noexcept
  {
    return !(o < *this);
  }

  bool
  operator>=(const stream &o) const noexcept
  {
    return !(*this < o);
  }

  bool
  operator==(const byte *buf) const noexcept
  {
    if ( !buf ) return false;
    const byte *p = __buffer->begin();
    for ( max_t i = 0; i < __size; ++i )
      if ( p[i] != buf[i] ) return false;
    return true;
  }

  bool
  operator!=(const byte *buf) const noexcept
  {
    return !(*this == buf);
  }

  template<is_string T>
  bool
  operator==(const T &str) const noexcept
  {
    if ( static_cast<usize>(__size) != str.size() * sizeof(typename T::value_type) ) return false;
    return operator==(reinterpret_cast<const byte *>(str.c_str()));
  }

  template<is_string T>
  bool
  operator!=(const T &str) const noexcept
  {
    return !(*this == str);
  }

  void
  clear()
  {
    __size = 0;
    micron::czero<__sz>(__buffer->begin());
  }

  void
  clear_valid()
  {
    if ( __size ) micron::memset(__buffer->begin(), 0, static_cast<usize>(__size));
    __size = 0;
  }

  void
  rewind() noexcept
  {
    __size = 0;
  }

  micron::buffer *
  pass()
  {
    __size = 0;
    return __buffer.release();
  }

  void
  receive(micron::buffer *ptr)
  {
    if ( !ptr ) return;
    if ( ptr->size() < max_size() ) ptr->resize(max_size());
    __buffer = ptr;
    rewind();
  }
};

template<int __sz = __buffer_size, int __chnk = __buffer_packet> class stream_view
{
  static_assert(__sz > 0 && __chnk > 0);
  max_t __size;
  micron::wptr<micron::buffer> __buffer;
  __intercept_holder __hook;

  void
  __check_fd(const fd_t &fd, const char *where) const
  {
    if ( fd.has_error() || fd.closed() ) exc<except::io_error>(where);
  }

  void
  __intercept()
  {
    if ( __hook.valid() ) __hook.call(__buffer->begin(), static_cast<usize>(__size));
  }

  usize
  __cap() const noexcept
  {
    usize bs = static_cast<usize>(__buffer->size());
    usize ts = static_cast<usize>(__sz);
    return bs < ts ? bs : ts;
  }

  usize
  __raw_append(const byte *src, usize len)
  {
    usize cap = __cap();
    usize used = static_cast<usize>(__size);
    usize avail = used < cap ? cap - used : 0;
    usize take = len < avail ? len : avail;
    if ( take ) micron::memmove(__buffer->begin() + __size, src, take);
    __size += static_cast<max_t>(take);
    return take;
  }

public:
  ~stream_view() { __hook.reset(); }

  stream_view() = delete;

  template<typename T> explicit stream_view(T &p) : __size(0), __buffer(p), __hook{} { }

  stream_view(const stream_view &) = delete;
  stream_view(stream_view &&) = delete;
  stream_view &operator=(const stream_view &) = delete;
  stream_view &operator=(stream_view &&) = delete;

  template<intercept_fn Fn>
  void
  set_intercept(Fn &&fn)
  {
    __hook.set(micron::forward<Fn>(fn));
  }

  void
  clear_intercept() noexcept
  {
    __hook.reset();
  }

  bool
  has_intercept() const noexcept
  {
    return __hook.valid();
  }

  void
  run_intercept()
  {
    if ( __size ) __intercept();
  }

  template<encode_fn Fn>
  usize
  encode_into(Fn &&fn, byte *dst, usize dst_cap) const
  {
    if ( __size == 0 ) return 0;
    const usize n = fn(dst, dst_cap, __buffer->begin(), static_cast<usize>(__size));
    return n <= dst_cap ? n : 0;
  }

  template<encode_fn Fn>
  usize
  encode_into(Fn &&fn, micron::buffer &dst) const
  {
    return encode_into(micron::move(fn), dst.begin(), dst.size());
  }

  stream_view &
  operator<<(const char *str)
  {
    if ( !str ) exc<except::io_error>("io::stream_view: null string");
    __raw_append(reinterpret_cast<const byte *>(str), micron::strlen(str));
    __intercept();
    return *this;
  }

  stream_view &
  operator<<(micron::string &&in)
  {
    return operator<<(static_cast<const micron::string &>(in));
  }

  template<is_string T>
  stream_view &
  operator<<(const T &in)
  {
    if ( in.empty() ) exc<except::io_error>("io::stream_view operator<<: input is empty.");
    __raw_append(reinterpret_cast<const byte *>(in.c_str()), in.size() * sizeof(typename T::value_type));
    __intercept();
    return *this;
  }

  template<is_container_or_string T>
    requires(!is_string<T>)
  stream_view &
  operator<<(const T &in)
  {
    if ( in.empty() ) exc<except::io_error>("io::stream_view operator<<: input is empty.");
    __raw_append(reinterpret_cast<const byte *>(in.begin()), in.size() * sizeof(typename T::value_type));
    __intercept();
    return *this;
  }

  max_t
  fill_from(const fd_t &in)
  {
    if ( !in.open() ) return -error::bad_file_number;
    const max_t before = __size;
    while ( static_cast<usize>(__size) < max_size() ) {
      const usize avail = max_size() - static_cast<usize>(__size);
      const usize chunk = chunk_size() < avail ? chunk_size() : avail;
      const max_t n = posix::read(in.fd, data() + __size, chunk);
      if ( n == -error::interrupted ) continue;
      if ( n < 0 && before == __size ) return n;
      if ( n <= 0 ) break;
      __size += n;
    }
    if ( __size > before ) __intercept();
    return __size - before;
  }

  stream_view &
  operator<<(const fd_t &in)
  {
    __check_fd(in, "io::stream_view operator<<: fd_t is closed or has an error");
    (void)fill_from(in);
    return *this;
  }

  max_t
  drain_to(const fd_t &out) noexcept
  {
    if ( !out.open() ) return -error::bad_file_number;
    usize done = 0;
    while ( done < static_cast<usize>(__size) ) {
      const usize left = static_cast<usize>(__size) - done;
      const usize chunk = left < chunk_size() ? left : chunk_size();
      const max_t n = posix::write(out.fd, data() + done, chunk);
      if ( n == -error::interrupted ) continue;
      if ( n <= 0 ) {
        if ( done == 0 ) return n < 0 ? n : -error::io_error;
        __size -= static_cast<max_t>(done);
        micron::memmove(data(), data() + done, static_cast<usize>(__size));
        return static_cast<max_t>(done);
      }
      done += static_cast<usize>(n);
    }
    rewind();
    return static_cast<max_t>(done);
  }

  stream_view &
  operator>>(const fd_t &out)
  {
    __check_fd(out, "io::stream_view operator>>: fd_t is closed or has an error");
    if ( drain_to(out) < 0 || !empty() ) exc<except::io_error>("io::stream_view operator>>: write failed.");
    return *this;
  }

  template<__stream_file F>
  max_t
  drain_to(const F &out) noexcept
  {
    const max_t n = drain_to(out.fd());
    if ( n > 0 ) out.invalidate_stat();
    return n;
  }

  template<__stream_file F>
  stream_view &
  operator>>(const F &out)
  {
    if ( drain_to(out) < 0 || !empty() ) exc<except::io_error>("io::stream_view operator>>: write failed.");
    return *this;
  }

  template<is_string T>
  stream_view &
  operator>>(T &out)
  {
    if ( __size == 0 ) return *this;
    dump(out);
    clear();
    return *this;
  }

  template<is_string T>
  void
  dump(T &out) const
  {
    if ( __size == 0 ) return;
    constexpr usize width = sizeof(typename T::value_type);
    if ( static_cast<usize>(__size) % width ) exc<except::io_error>("io::stream: incomplete string element");
    out.append(reinterpret_cast<const typename T::value_type *>(__buffer->begin()), static_cast<usize>(__size) / width);
  }

  void
  dump(micron::buffer &out) const
  {
    if ( __size == 0 ) return;
    if ( out.size() < static_cast<usize>(__size) ) out.resize(static_cast<usize>(__size));
    micron::memcpy(out.begin(), __buffer->begin(), static_cast<usize>(__size));
  }

  usize
  dump(byte *dst, usize dst_cap) const
  {
    usize copy = static_cast<usize>(__size) < dst_cap ? static_cast<usize>(__size) : dst_cap;
    micron::memcpy(dst, __buffer->begin(), copy);
    return copy;
  }

  const byte *
  data() const noexcept
  {
    return __buffer->begin();
  }

  byte *
  data() noexcept
  {
    return __buffer->begin();
  }

  max_t
  size() const noexcept
  {
    return __size;
  }

  usize
  max_size() const noexcept
  {
    return __cap();
  }

  usize
  chunk_size() const noexcept
  {
    return static_cast<usize>(__chnk);
  }

  bool
  empty() const noexcept
  {
    return __size == 0;
  }

  bool
  full(usize extra = 0) const noexcept
  {
    return static_cast<usize>(__size) >= __cap() || extra >= __cap() - static_cast<usize>(__size);
  }

  byte *
  begin() noexcept
  {
    return __buffer->begin();
  }

  byte *
  end() noexcept
  {
    return __buffer->begin() + __size;
  }

  const byte *
  begin() const noexcept
  {
    return __buffer->begin();
  }

  const byte *
  end() const noexcept
  {
    return __buffer->begin() + __size;
  }

  bool
  operator==(const stream_view &o) const noexcept
  {
    if ( __size != o.__size ) return false;
    const byte *a = __buffer->begin();
    const byte *b = o.__buffer->begin();
    for ( max_t i = 0; i < __size; ++i )
      if ( a[i] != b[i] ) return false;
    return true;
  }

  bool
  operator!=(const stream_view &o) const noexcept
  {
    return !(*this == o);
  }

  bool
  operator<(const stream_view &o) const noexcept
  {
    const byte *a = __buffer->begin();
    const byte *b = o.__buffer->begin();
    max_t n = __size < o.__size ? __size : o.__size;
    for ( max_t i = 0; i < n; ++i ) {
      if ( a[i] < b[i] ) return true;
      if ( a[i] > b[i] ) return false;
    }
    return __size < o.__size;
  }

  bool
  operator>(const stream_view &o) const noexcept
  {
    return o < *this;
  }

  bool
  operator<=(const stream_view &o) const noexcept
  {
    return !(o < *this);
  }

  bool
  operator>=(const stream_view &o) const noexcept
  {
    return !(*this < o);
  }

  template<int S, int C, bool IS>
  bool
  operator==(const stream<S, C, IS> &o) const noexcept
  {
    if ( __size != o.size() ) return false;
    const byte *a = __buffer->begin();
    const byte *b = o.data();
    for ( max_t i = 0; i < __size; ++i )
      if ( a[i] != b[i] ) return false;
    return true;
  }

  template<is_string T>
  bool
  operator==(const T &str) const noexcept
  {
    if ( static_cast<usize>(__size) != str.size() * sizeof(typename T::value_type) ) return false;
    const byte *p = __buffer->begin();
    const byte *s = reinterpret_cast<const byte *>(str.c_str());
    for ( max_t i = 0; i < __size; ++i )
      if ( p[i] != s[i] ) return false;
    return true;
  }

  template<is_string T>
  bool
  operator!=(const T &str) const noexcept
  {
    return !(*this == str);
  }

  void
  clear()
  {
    __size = 0;
    if ( __cap() ) micron::memset(__buffer->begin(), 0, __cap());
  }

  void
  clear_valid()
  {
    if ( __size ) micron::memset(__buffer->begin(), 0, static_cast<usize>(__size));
    __size = 0;
  }

  void
  rewind() noexcept
  {
    __size = 0;
  }
};

template<int SZ_A, int CK_A, int SZ_B, int CK_B>
inline void
pipe(stream<SZ_A, CK_A> &src, stream<SZ_B, CK_B> &dst)
{
  if ( src.empty() || static_cast<const void *>(&src) == static_cast<const void *>(&dst) ) return;
  const usize n = static_cast<usize>(src.size() < dst.remaining() ? src.size() : dst.remaining());
  if ( n ) dst.append(src.data(), n);
  src.consume(n);
}

template<int SZ_A, int CK_A, int SZ_B, int CK_B, encode_fn Fn>
inline void
pipe_encode(stream<SZ_A, CK_A> &src, stream<SZ_B, CK_B> &dst, Fn &&fn)
{
  if ( src.empty() || dst.full() || static_cast<const void *>(&src) == static_cast<const void *>(&dst) ) return;
  micron::buffer tmp(static_cast<usize>(dst.remaining()));
  const usize n = src.encode_into(micron::forward<Fn>(fn), tmp.begin(), static_cast<usize>(dst.remaining()));
  if ( n == 0 ) return;
  dst.append(tmp.data(), n);
  src.rewind();
}

template<int SZ, int CK, bool IS>
inline bool
operator==(const byte *buf, const stream<SZ, CK, IS> &s) noexcept
{
  return s == buf;
}

template<int SZ, int CK, bool IS>
inline bool
operator!=(const byte *buf, const stream<SZ, CK, IS> &s) noexcept
{
  return !(s == buf);
}

};      // namespace io
};      // namespace micron
