//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"
#include "../kernel.hpp"
#include "../memory_block.hpp"
#include "../sum.hpp"
#include "../type_traits.hpp"
#include "../vector/vector.hpp"

#include "../bsd/sys/stat.hpp"
#include "../bsd/io/sys.hpp"

#include "bits.hpp"
#include "fn.hpp"
#include "os/os_file.hpp"
#include "paths.hpp"

// ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
// io::flash

namespace micron
{
namespace io
{
namespace flash
{

enum class tier : u8 { none, basic };
struct engine_opts { u32 entries = 256; };

struct completion {
  u64 user_data;
  i32 res;
};

// FreeBSD keeps a reference to each aiocb until aio_return. Keep requests at
// fixed addresses, including when a batch is submitted in several pieces.
class engine
{
  struct aiocb {
    int fd;
    i64 offset;
    void *buf;
    usize count;
    u64 spare[2];
    int opcode, priority;
    long kernel[3];
    sigevent_t event;
  };
  static_assert(sizeof(aiocb) == 160 && __builtin_offsetof(aiocb, event) == 80);

  struct job {
    aiocb cb;
    completion result;
    long call;
    bool pending;
  };
  job *jobs = nullptr;
  u32 capacity = 0, head = 0, used = 0, submitted = 0;

  job &at(u32 i) { return jobs[(head + i) % capacity]; }

  static bool
  finish(job &j, bool block) noexcept
  {
    if ( !j.pending ) return true;
    const aiocb *cb = &j.cb;
    for ( ;; ) {
      long r = micron::syscall(SYS_aio_error, cb);
      if ( r != error::in_progress && r != -error::in_progress ) break;
      if ( !block ) return false;
      micron::syscall(SYS_aio_suspend, &cb, 1, nullptr);
    }
    j.result.res = static_cast<i32>(micron::syscall(SYS_aio_return, cb));
    j.pending = false;
    return true;
  }

public:
  engine() = default;
  explicit engine(engine_opts opts) { init(opts); }
  engine(const engine &) = delete;
  engine &operator=(const engine &) = delete;

  ~engine()
  {
    for ( u32 i = 0; i < submitted; ++i ) finish(at(i), true);
    if ( jobs ) micron::munmap(reinterpret_cast<addr_t *>(jobs), capacity * sizeof(job));
  }

  i32 init(engine_opts opts = {})
  {
    if ( jobs || !opts.entries || opts.entries > 65536 ) return -error::invalid_arg;
    auto *mem = micron::mmap(nullptr, sizeof(job) * opts.entries, prot_read | prot_write, map_private | map_anon, -1, 0);
    if ( mmap_failed(mem) ) return static_cast<i32>(reinterpret_cast<long>(mem));
    jobs = reinterpret_cast<job *>(mem);
    capacity = opts.entries;
    return 0;
  }

  bool live() const noexcept { return jobs != nullptr; }
  tier level() const noexcept { return live() ? tier::basic : tier::none; }

  i32 queue(long call, i32 fd, void *data, u32 count, u64 offset, u64 tag)
  {
    if ( !live() ) return -error::bad_syscall;
    if ( used == capacity ) return -error::try_again;
    auto &j = at(used++);
    j = {};
    j.call = call;
    j.cb.fd = fd;
    j.cb.buf = data;
    j.cb.count = count;
    j.cb.offset = static_cast<i64>(offset);
    j.result.user_data = tag;
    return 0;
  }

  i32 submit()
  {
    if ( !live() ) return -error::bad_syscall;
    const i32 count = used - submitted;
    while ( submitted < used ) {
      auto &j = at(submitted++);
      const long r = j.call == SYS_aio_fsync ? micron::syscall(j.call, posix::o_sync, &j.cb) : micron::syscall(j.call, &j.cb);
      j.pending = r == 0;
      j.result.res = static_cast<i32>(r);
    }
    return count;
  }

  i32 submit_wait(u32 n)
  {
    if ( n > used ) return -error::invalid_arg;
    const auto rc = submit();
    if ( rc < 0 ) return rc;
    for ( u32 i = 0; i < n; ++i ) finish(at(i), true);
    return rc;
  }

  bool pop(completion &out, bool block)
  {
    if ( !submitted || !finish(at(0), block) ) return false;
    out = at(0).result;
    head = (head + 1) % capacity;
    --used;
    --submitted;
    return true;
  }
};

inline engine &
default_engine() noexcept
{
  static thread_local engine e{ engine_opts{} };
  return e;
}

namespace __impl
{
inline constexpr u32 __max_chunk = 1u << 30;

[[gnu::always_inline]] inline i32
__guard(engine &eng) noexcept
{
  return eng.live() ? 0 : -error::bad_syscall;
}

template<bool Write>
inline max_t
__rw(engine &eng, i32 fd, void *buf, usize cnt, u64 off) noexcept
{
  if ( i32 e = __guard(eng) ) [[unlikely]]
    return e;
  byte *p = static_cast<byte *>(buf);
  usize done = 0;
  const bool positional = off != static_cast<u64>(-1);
  while ( done < cnt ) {
    u32 chunk = static_cast<u32>((cnt - done) < __max_chunk ? (cnt - done) : __max_chunk);
    const long r = positional ? micron::syscall(Write ? SYS_pwrite : SYS_pread, fd, p + done, chunk, off + done)
                              : micron::syscall(Write ? SYS_write : SYS_read, fd, p + done, chunk);
    if ( r < 0 ) [[unlikely]] {
      if ( r == -error::interrupted ) continue;
      if ( r == -error::try_again && done ) break;
      return done ? static_cast<max_t>(done) : r;
    }
    if ( r == 0 ) break;
    done += static_cast<usize>(r);
  }
  return static_cast<max_t>(done);
}

inline constexpr usize __probe_size = 64 * 1024;

};      // namespace __impl

template<typename T>
max_t
read(i32 fd, T *buf, usize cnt, engine &eng = default_engine())
{
  return __impl::__rw<false>(eng, fd, buf, cnt * sizeof(T), static_cast<u64>(-1));
}

template<typename T>
max_t
read(fd_t fd, T *buf, usize cnt, engine &eng = default_engine())
{
  return __impl::__rw<false>(eng, fd.fd, buf, cnt * sizeof(T), static_cast<u64>(-1));
}

template<typename T>
max_t
pread(i32 fd, T *buf, usize cnt, u64 off, engine &eng = default_engine())
{
  return __impl::__rw<false>(eng, fd, buf, cnt * sizeof(T), off);
}

template<typename T>
max_t
pread(fd_t fd, T *buf, usize cnt, u64 off, engine &eng = default_engine())
{
  return __impl::__rw<false>(eng, fd.fd, buf, cnt * sizeof(T), off);
}

template<typename T = byte>
max_t
write(i32 fd, const T *buf, usize cnt, engine &eng = default_engine())
{
  return __impl::__rw<true>(eng, fd, const_cast<T *>(buf), cnt * sizeof(T), static_cast<u64>(-1));
}

template<typename T = byte>
max_t
write(fd_t fd, const T *buf, usize cnt, engine &eng = default_engine())
{
  return __impl::__rw<true>(eng, fd.fd, const_cast<T *>(buf), cnt * sizeof(T), static_cast<u64>(-1));
}

template<typename T = byte>
max_t
pwrite(i32 fd, const T *buf, usize cnt, u64 off, engine &eng = default_engine())
{
  return __impl::__rw<true>(eng, fd, const_cast<T *>(buf), cnt * sizeof(T), off);
}

template<typename T = byte>
max_t
pwrite(fd_t fd, const T *buf, usize cnt, u64 off, engine &eng = default_engine())
{
  return __impl::__rw<true>(eng, fd.fd, const_cast<T *>(buf), cnt * sizeof(T), off);
}

inline max_t
fsync(i32 fd, engine &eng = default_engine())
{
  if ( !eng.live() ) return -error::bad_syscall;
  return posix::fsync(fd);
}

inline max_t
fsync(fd_t fd, engine &eng = default_engine())
{
  if ( !eng.live() ) return -error::bad_syscall;
  return posix::fsync(fd);
}

inline max_t
fdatasync(i32 fd, engine &eng = default_engine())
{
  if ( !eng.live() ) return -error::bad_syscall;
  return posix::fdatasync(fd);
}

inline max_t
fdatasync(fd_t fd, engine &eng = default_engine())
{
  if ( !eng.live() ) return -error::bad_syscall;
  return posix::fdatasync(fd);
}

inline max_t
fallocate(i32 fd, i32 mode, u64 off, u64 len, engine &eng = default_engine())
{
  if ( !eng.live() ) return -error::bad_syscall;
  return posix::fallocate(fd, mode, off, len);
}

inline max_t
fadvise(i32 fd, u64 off, u64 len, i32 advice, engine &eng = default_engine())
{
  if ( !eng.live() ) return -error::bad_syscall;
  return posix::fadvise(fd, off, len, advice);
}

inline max_t
ftruncate(i32 fd, u64 len, engine &eng = default_engine())
{
  if ( !eng.live() ) return -error::bad_syscall;
  return posix::ftruncate(fd, len);
}

inline max_t
fstat(i32 fd, posix::stat_t &out, engine &eng = default_engine())
{
  if ( !eng.live() ) return -error::bad_syscall;
  return posix::fstat(fd, out);
}

inline i32
queue_read(engine &eng, i32 fd, void *buf, u32 n, u64 off, u64 tag)
{
  return eng.queue(SYS_aio_read, fd, buf, n, off, tag);
}

inline i32
queue_write(engine &eng, i32 fd, const void *buf, u32 n, u64 off, u64 tag)
{
  return eng.queue(SYS_aio_write, fd, const_cast<void *>(buf), n, off, tag);
}

inline i32
queue_fsync(engine &eng, i32 fd, u64 tag)
{
  return eng.queue(SYS_aio_fsync, fd, nullptr, 0, 0, tag);
}

inline i32
submit(engine &eng)
{
  if ( i32 e = __impl::__guard(eng) ) [[unlikely]]
    return e;
  return eng.submit();
}

inline i32
submit_wait(engine &eng, u32 n)
{
  if ( i32 e = __impl::__guard(eng) ) [[unlikely]]
    return e;
  return eng.submit_wait(n);
}

[[nodiscard]] inline bool
reap(engine &eng, completion &out) noexcept
{
  return eng.live() && eng.pop(out, false);
}

inline i32
wait(engine &eng, completion &out) noexcept
{
  if ( i32 e = __impl::__guard(eng) ) [[unlikely]]
    return e;
  return eng.pop(out, true) ? 0 : -error::try_again;
}

template<typename Fn>
  requires micron::invocable<Fn, u64, i32>
i32
drain(engine &eng, u32 n, Fn &&fn)
{
  if ( i32 e = __impl::__guard(eng) ) [[unlikely]]
    return e;
  u32 got = 0;
  while ( got < n ) {
    completion c{};
    int rc = flash::wait(eng, c);
    if ( rc < 0 ) return rc;
    fn(c.user_data, c.res);
    got++;
  }
  return 0;
}

inline constexpr usize chain_max = 8;
[[nodiscard]] inline bool
available(engine &eng = default_engine()) noexcept
{
  return eng.live() && eng.level() >= tier::basic;
}

inline constexpr usize name_cap = 128;

inline micron::sstr<name_cap>
__short_name(const char *p) noexcept
{
  if ( p == nullptr ) return micron::sstr<name_cap>{};
  usize n = 0;
  while ( p[n] != '\0' ) n++;
  return micron::sstr<name_cap>(n < name_cap ? p : p + (n - (name_cap - 1)));
}

class file
{
  fd_t __handle{ posix::invalid_fd };
  engine *__eng = nullptr;
  u64 __cursor = 0;
  micron::sstr<name_cap> fname;

  i32
  __check() const noexcept
  {
    if ( __eng == nullptr || !__eng->live() ) return -error::bad_syscall;
    if ( __handle.fd < 0 ) return __handle.fd;
    return 0;
  }

public:
  file() = default;

  file(const io::path_t &p, const modes m = modes::read, const open_opts &opts = {}, engine &eng = default_engine())
      : __eng(&eng), fname(__short_name(p.c_str()))
  {
    if ( !eng.live() ) {
      __handle = fd_t{ -error::bad_syscall };
      return;
    }
    const auto r = posix::open(p.c_str(), compose_open_flags(m, opts), opts.perms);
    __handle = fd_t{ static_cast<i32>(r) };
  }

  file(fd_t adopt, const char *recorded_name, engine &eng = default_engine())
      : __handle(adopt), __eng(&eng), fname(__short_name(recorded_name))
  {
  }

  file(const file &) = delete;
  file &operator=(const file &) = delete;

  file(file &&o) noexcept : __handle(o.__handle), __eng(o.__eng), __cursor(o.__cursor), fname(o.fname)
  {
    o.__handle = fd_t{ posix::invalid_fd };
    o.__eng = nullptr;
  }

  file &
  operator=(file &&o) noexcept
  {
    if ( this != &o ) {
      close();
      __handle = o.__handle;
      __eng = o.__eng;
      __cursor = o.__cursor;
      fname = o.fname;
      o.__handle = fd_t{ posix::invalid_fd };
      o.__eng = nullptr;
    }
    return *this;
  }

  ~file() { close(); }

  [[nodiscard]] bool
  valid() const noexcept
  {
    return __handle.fd >= 0 && __eng != nullptr;
  }

  explicit
  operator bool() const noexcept
  {
    return valid();
  }

  [[nodiscard]] fd_t
  fd() const noexcept
  {
    return __handle;
  }

  [[nodiscard]] i32
  raw_fd() const noexcept
  {
    return __handle.fd;
  }

  [[nodiscard]] const micron::sstr<name_cap> &
  name() const noexcept
  {
    return fname;
  }

  [[nodiscard]] u64
  tell() const noexcept
  {
    return __cursor;
  }

  u64
  seek(u64 off) noexcept
  {
    __cursor = off;
    return __cursor;
  }

  void
  rewind() noexcept
  {
    __cursor = 0;
  }

  max_t
  read(void *p, usize n)
  {
    if ( i32 e = __check() ) [[unlikely]]
      return e;
    max_t r = flash::pread(__handle.fd, static_cast<byte *>(p), n, __cursor, *__eng);
    if ( r > 0 ) __cursor += static_cast<u64>(r);
    return r;
  }

  max_t
  read_at(u64 off, void *p, usize n)
  {
    if ( i32 e = __check() ) [[unlikely]]
      return e;
    return flash::pread(__handle.fd, static_cast<byte *>(p), n, off, *__eng);
  }

  max_t
  write(const void *p, usize n)
  {
    if ( i32 e = __check() ) [[unlikely]]
      return e;
    max_t r = flash::pwrite(__handle.fd, static_cast<const byte *>(p), n, __cursor, *__eng);
    if ( r > 0 ) __cursor += static_cast<u64>(r);
    return r;
  }

  max_t
  write_at(u64 off, const void *p, usize n)
  {
    if ( i32 e = __check() ) [[unlikely]]
      return e;
    return flash::pwrite(__handle.fd, static_cast<const byte *>(p), n, off, *__eng);
  }

  template<typename T>
    requires(is_string<T> || (is_contiguous_container<T> && micron::is_trivially_copyable_v<typename T::value_type>))
  max_t
  write(const T &c)
  {
    return write(static_cast<const void *>(c.data()), micron::string_len(c) * sizeof(typename T::value_type));
  }

  template<usize N>
  max_t
  write(const char (&lit)[N])
  {
    return write(static_cast<const void *>(lit), N - 1);
  }

  max_t
  write(const char *cstr)
  {
    usize n = 0;
    while ( cstr[n] ) n++;
    return write(static_cast<const void *>(cstr), n);
  }

  template<typename T>
    requires(micron::is_trivially_copyable_v<T> && !is_string<T> && !is_iterable_container<T> && !micron::is_pointer_v<T>
             && !micron::is_array_v<T> && !fn_like<T>)
  max_t
  write(const T &obj)
  {
    return write(static_cast<const void *>(&obj), sizeof(T));
  }

  template<typename T>
    requires((is_string<T> || is_contiguous_container<T>) && micron::is_trivially_copyable_v<typename T::value_type>)
  T
  read()
  {
    T out{};
    if ( __check() != 0 ) [[unlikely]]
      return out;
    max_t sz = size();
    if ( sz > static_cast<max_t>(__cursor) ) {
      usize want = static_cast<usize>(sz - static_cast<max_t>(__cursor));
      out.reserve(want / sizeof(typename T::value_type) + 1);
      out.set_size(want / sizeof(typename T::value_type));
      max_t r = read(static_cast<void *>(out.data()), want);
      if ( r < 0 ) {
        out.set_size(0);
        return out;
      }
      out.set_size(static_cast<usize>(r) / sizeof(typename T::value_type));
      return out;
    }

    if constexpr ( sizeof(typename T::value_type) == 1 && requires(T t, typename T::value_type v) { t.push_back(v); } ) {
      byte chunk[4096];
      for ( ;; ) {
        max_t r = read(chunk, sizeof(chunk));
        if ( r <= 0 ) break;
        for ( max_t i = 0; i < r; i++ ) out.push_back(static_cast<typename T::value_type>(chunk[i]));
      }
    }
    return out;
  }

  template<typename T>
    requires((is_string<T> || is_contiguous_container<T>) && micron::is_trivially_copyable_v<typename T::value_type>)
  max_t
  read(T &out)
  {
    return read(static_cast<void *>(out.data()), out.size() * sizeof(typename T::value_type));
  }

  i32
  stat(posix::stat_t &out)
  {
    if ( i32 e = __check() ) [[unlikely]]
      return e;
    max_t r = flash::fstat(__handle.fd, out, *__eng);
    return static_cast<i32>(r);
  }

  max_t
  size()
  {
    posix::stat_t sx{};
    i32 e = stat(sx);
    if ( e < 0 ) return e;
    return static_cast<max_t>(sx.st_size);
  }

  i32
  sync()
  {
    if ( i32 e = __check() ) [[unlikely]]
      return e;
    return static_cast<i32>(flash::fsync(__handle.fd, *__eng));
  }

  i32
  datasync()
  {
    if ( i32 e = __check() ) [[unlikely]]
      return e;
    return static_cast<i32>(flash::fdatasync(__handle.fd, *__eng));
  }

  i32
  allocate(u64 off, u64 len)
  {
    if ( i32 e = __check() ) [[unlikely]]
      return e;
    return static_cast<i32>(flash::fallocate(__handle.fd, 0, off, len, *__eng));
  }

  i32
  advise(u64 off, u64 len, i32 advice)
  {
    if ( i32 e = __check() ) [[unlikely]]
      return e;
    return static_cast<i32>(flash::fadvise(__handle.fd, off, len, advice, *__eng));
  }

  i32
  truncate(u64 len)
  {
    if ( i32 e = __check() ) [[unlikely]]
      return e;
    return static_cast<i32>(flash::ftruncate(__handle.fd, len, *__eng));
  }

  void
  close()
  {
    if ( __handle.fd >= 0 ) (void)posix::close(__handle.fd);
    __handle = fd_t{ posix::invalid_fd };
  }

  template<typename Fn>
    requires(fn_like<Fn> && micron::is_invocable_v<Fn> && !micron::is_void_v<micron::invoke_result_t<Fn>>)
  max_t
  write(Fn &&fn)
  {
    auto v = micron::forward<Fn>(fn)();
    return write(v);
  }

  template<typename Fn>
    requires(micron::is_invocable_v<Fn, micron::string>)
  auto
  read(Fn &&fn) -> micron::option<__unit_if_void_t<micron::invoke_result_t<Fn, micron::string>>, io::error_t>
  {
    using R = __unit_if_void_t<micron::invoke_result_t<Fn, micron::string>>;
    if ( i32 e = __check() ) [[unlikely]]
      return micron::option<R, io::error_t>{ io::error_t(e) };
    micron::string s = read<micron::string>();
    if constexpr ( micron::is_void_v<micron::invoke_result_t<Fn, micron::string>> ) {
      micron::forward<Fn>(fn)(micron::move(s));
      return micron::option<R, io::error_t>{ unit_t{} };
    } else {
      return micron::option<R, io::error_t>{ micron::forward<Fn>(fn)(micron::move(s)) };
    }
  }

  template<typename Fn>
    requires(micron::is_invocable_v<Fn, micron::string> && is_string<micron::invoke_result_t<Fn, micron::string>>)
  max_t
  modify(Fn &&fn)
  {
    if ( i32 e = __check() ) [[unlikely]]
      return e;
    micron::string in = read<micron::string>();
    micron::string out = micron::forward<Fn>(fn)(micron::move(in));
    if ( i32 t = truncate(0); t < 0 ) return t;
    seek(0);
    return write(out);
  }
};

namespace __impl
{

template<typename F, typename T>
inline max_t
__fill(F &f, T &buf, usize &got, usize cap) noexcept
{
  if ( got >= cap ) return 0;
  const max_t r = f.read_at(got, static_cast<void *>(buf.data() + got), cap - got);
  if ( r < 0 ) return r;
  got += static_cast<usize>(r);
  return r;
}

template<typename F, typename T>
inline i32
__finish_large(F &f, T &buf, usize &got, usize cap, engine &eng)
{
  posix::stat_t sx{};
  const max_t st = flash::fstat(f.raw_fd(), sx, eng);
  if ( st >= 0 && sx.st_size > 0 ) {
    const usize want = static_cast<usize>(sx.st_size);
    if ( want <= got ) return 0;
    buf.reserve(want + 1);
    buf.set_size(want);
    const max_t r = __fill(f, buf, got, want);
    return r < 0 ? static_cast<i32>(r) : 0;
  }

  while ( got == cap ) {
    cap *= 4;
    buf.reserve(cap + 1);
    buf.set_size(cap);
    const max_t r = __fill(f, buf, got, cap);
    if ( r < 0 ) return static_cast<i32>(r);
  }
  return 0;
}
};      // namespace __impl

inline flash::file
open_file(const io::path_t &p, const modes m = modes::read, const open_opts &opts = {}, engine &eng = default_engine())
{
  return flash::file(p, m, opts, eng);
}

inline flash::file
create_file(const io::path_t &p, u32 mode = posix::mode_file, engine &eng = default_engine())
{
  open_opts o{};
  o.perms = mode;
  return flash::file(p, modes::write, o, eng);
}

template<typename T = micron::string>
  requires((is_string<T> || is_contiguous_container<T>) && sizeof(typename T::value_type) == 1)
micron::option<T, io::error_t>
read_file(const io::path_t &p, engine &eng = default_engine())
{
  using Ret = micron::option<T, io::error_t>;
  if ( !available(eng) ) return Ret{ io::error_t(-error::bad_syscall) };

  flash::file f = open_file(p, modes::read, {}, eng);
  if ( !f.valid() ) return Ret{ io::error_t(f.raw_fd()) };

  T out{};
  usize cap = __impl::__probe_size;
  out.reserve(cap + 1);
  out.set_size(cap);
  usize got = 0;
  const max_t pr = __impl::__fill(f, out, got, cap);
  if ( pr < 0 ) return Ret{ io::error_t(static_cast<i32>(pr)) };
  if ( got < cap ) {
    out.set_size(got);
    return Ret{ micron::move(out) };
  }
  if ( i32 e = __impl::__finish_large(f, out, got, cap, eng) ) return Ret{ io::error_t(e) };
  out.set_size(got);
  return Ret{ micron::move(out) };
}

template<typename T>
  requires((is_string<T> || is_contiguous_container<T>) && sizeof(typename T::value_type) == 1)
max_t
read_file(const io::path_t &p, T &target, engine &eng = default_engine())
{
  if ( !available(eng) ) return -error::bad_syscall;

  flash::file f = open_file(p, modes::read, {}, eng);
  if ( !f.valid() ) return f.raw_fd();

  if constexpr ( requires(T t, usize n) {
                   t.reserve(n);
                   t.set_size(n);
                 } ) {

    usize cap = __impl::__probe_size;
    if constexpr ( requires(T t) { t.capacity(); } ) {
      if ( target.capacity() > cap + 1 ) cap = target.capacity() - 1;
    }
    usize got = 0;
    target.reserve(cap + 1);
    target.set_size(cap);
    const max_t pr = __impl::__fill(f, target, got, cap);
    if ( pr < 0 ) {
      target.set_size(0);
      return pr;
    }
    if ( got == cap ) {
      if ( i32 e = __impl::__finish_large(f, target, got, cap, eng) ) {
        target.set_size(0);
        return e;
      }
    }
    target.set_size(got);
    return static_cast<max_t>(got);
  } else if constexpr ( requires(T t) { t.max_size(); } ) {

    const usize cap = target.max_size();
    usize got = 0;
    while ( got < cap ) {
      const max_t r = f.read_at(got, static_cast<void *>(target.data() + got), cap - got);
      if ( r < 0 ) return r;
      if ( r == 0 ) break;
      got += static_cast<usize>(r);
    }
    if ( got == cap ) {
      byte probe = 0;
      if ( f.read_at(got, &probe, 1) > 0 ) [[unlikely]]
        return -error::file_too_big;
    }
    if constexpr ( requires(T t, usize n) { t.set_size(n); } ) target.set_size(got);
    return static_cast<max_t>(got);
  } else {
    return f.read(target);
  }
}

template<typename C>
max_t
write_file(const io::path_t &p, const C &c, engine &eng = default_engine())
{
  if ( !available(eng) ) return -error::bad_syscall;
  open_opts o{};
  flash::file f(p, modes::write, o, eng);
  if ( !f.valid() ) return f.raw_fd();
  return f.write(c);
}

template<typename C>
max_t
write_file_sync(const io::path_t &p, const C &c, engine &eng = default_engine())
{
  if ( !available(eng) ) return -error::bad_syscall;
  open_opts o{};
  flash::file f(p, modes::write, o, eng);
  if ( !f.valid() ) return f.raw_fd();
  const max_t n = f.write(c);
  if ( n < 0 ) return n;
  if ( const max_t s = f.sync(); s < 0 ) return s;
  return n;
}

template<typename C>
max_t
append_file(const io::path_t &p, const C &c, engine &eng = default_engine())
{
  if ( !available(eng) ) return -error::bad_syscall;
  open_opts o{};
  flash::file f(p, modes::append, o, eng);
  if ( !f.valid() ) return f.raw_fd();

  return f.write(c);
}

inline max_t
remove(const io::path_t &p, engine &eng = default_engine())
{
  if ( !available(eng) ) return -error::bad_syscall;
  return micron::syscall(SYS_unlinkat, posix::at_fdcwd, p.c_str(), 0);
}

inline max_t
rename(const io::path_t &from, const io::path_t &to, engine &eng = default_engine())
{
  if ( !available(eng) ) return -error::bad_syscall;
  return micron::syscall(SYS_rename, from.c_str(), to.c_str());
}

inline max_t
mkdir(const io::path_t &p, u32 mode = posix::mode_dir, engine &eng = default_engine())
{
  if ( !available(eng) ) return -error::bad_syscall;
  return micron::syscall(SYS_mkdir, p.c_str(), mode);
}

inline micron::option<posix::stat_t, io::error_t>
stat(const io::path_t &p, engine &eng = default_engine())
{
  using Ret = micron::option<posix::stat_t, io::error_t>;
  if ( !available(eng) ) return Ret{ io::error_t(-error::bad_syscall) };
  posix::stat_t sx{};
  max_t r = posix::stat(p.c_str(), sx);
  if ( r < 0 ) return Ret{ io::error_t(static_cast<i32>(r)) };
  return Ret{ sx };
}

inline posix::off64_t
file_size(const io::path_t &p, engine &eng = default_engine())
{
  auto r = stat(p, eng);
  if ( r.is_second() ) return -1;
  return static_cast<posix::off64_t>(r.template cast<posix::stat_t>().st_size);
}

inline bool
exists(const io::path_t &p, engine &eng = default_engine())
{
  return stat(p, eng).is_first();
}

inline max_t
copy(const io::path_t &from, const io::path_t &to, engine &eng = default_engine())
{
  if ( !available(eng) ) return -error::bad_syscall;
  flash::file src = open_file(from, modes::read, {}, eng);
  if ( !src.valid() ) return src.raw_fd();
  open_opts o{};
  flash::file dst(to, modes::write, o, eng);
  if ( !dst.valid() ) return dst.raw_fd();

  const i32 sfd = src.raw_fd();
  const i32 dfd = dst.raw_fd();

  byte buf[16384];
  constexpr usize cap = sizeof(buf);
  u64 total = 0;
  for ( ;; ) {
    const max_t r = flash::pread(sfd, buf, cap, total, eng);
    if ( r < 0 ) return r;
    if ( r == 0 ) break;
    usize wrote = 0;
    while ( wrote < static_cast<usize>(r) ) {
      const max_t w = flash::pwrite(dfd, buf + wrote, static_cast<usize>(r) - wrote, total + wrote, eng);
      if ( w < 0 ) return w;
      if ( w == 0 ) return -error::io_error;
      wrote += static_cast<usize>(w);
    }
    total += static_cast<u64>(wrote);
  }
  return static_cast<max_t>(total);
}

inline max_t
move(const io::path_t &from, const io::path_t &to, engine &eng = default_engine())
{
  max_t r = rename(from, to, eng);
  if ( r == 0 || -r != error::cross_device_link ) return r;
  if ( max_t c = copy(from, to, eng); c < 0 ) return c;
  return remove(from, eng);
}

template<typename T = micron::string>
  requires((is_string<T> || is_contiguous_container<T>) && sizeof(typename T::value_type) == 1)
micron::vector<micron::option<T, io::error_t>>
read_files(const micron::vector<io::path_t> &paths, engine &eng = default_engine())
{
  using Opt = micron::option<T, io::error_t>;
  micron::vector<Opt> out;
  out.reserve(paths.size());
  for ( usize i = 0; i < paths.size(); ++i ) out.push_back(read_file<T>(paths[i], eng));
  return out;
}

template<typename T = micron::string, typename... P>
  requires(sizeof...(P) > 0 && (micron::same_as<micron::remove_cvref_t<P>, io::path_t> && ...))
micron::vector<micron::option<T, io::error_t>>
read_files(const P &...paths)
{
  micron::vector<io::path_t> v;
  (v.push_back(paths), ...);
  return read_files<T>(v);
}

template<typename T>
  requires((is_string<T> || is_contiguous_container<T>) && sizeof(typename T::value_type) == 1)
max_t
read_files(const micron::vector<io::path_t> &paths, micron::vector<micron::option<T, io::error_t>> &target, engine &eng = default_engine())
{
  micron::vector<micron::option<T, io::error_t>> results = read_files<T>(paths, eng);
  max_t ok = 0;
  target.reserve(target.size() + results.size());
  for ( usize i = 0; i < results.size(); i++ ) {
    if ( results[i].is_first() ) ok++;
    target.push_back(micron::move(results[i]));
  }
  return ok;
}

struct write_spec {
  io::path_t path;
  const byte *data;
  usize len;
};

inline micron::vector<micron::option<max_t, io::error_t>>
write_files(const micron::vector<write_spec> &specs, engine &eng = default_engine())
{
  using Opt = micron::option<max_t, io::error_t>;
  micron::vector<Opt> out;
  out.reserve(specs.size());
  for ( usize i = 0; i < specs.size(); ++i ) {
    auto f = open_file(specs[i].path, modes::write, {}, eng);
    const auto r = f.valid() ? f.write(specs[i].data, specs[i].len) : f.raw_fd();
    if ( r < 0 ) out.push_back(Opt{ io::error_t(static_cast<i32>(r)) });
    else out.push_back(Opt{ static_cast<max_t>(r) });
  }
  return out;
}

inline micron::vector<micron::option<posix::stat_t, io::error_t>>
stat_many(const micron::vector<io::path_t> &paths, engine &eng = default_engine())
{
  using Opt = micron::option<posix::stat_t, io::error_t>;
  micron::vector<Opt> out;
  out.reserve(paths.size());
  for ( usize i = 0; i < paths.size(); ++i ) out.push_back(stat(paths[i], eng));
  return out;
}

template<typename Fn>
  requires(micron::invocable<Fn, flash::file &>
           && micron::distinct<__unit_if_void_t<micron::invoke_result_t<Fn, flash::file &>>, io::error_t>)
auto
with_file(const io::path_t &p, const modes m, Fn &&fn, engine &eng = default_engine())
    -> micron::option<__unit_if_void_t<micron::invoke_result_t<Fn, flash::file &>>, io::error_t>
{
  using Ret = micron::option<__unit_if_void_t<micron::invoke_result_t<Fn, flash::file &>>, io::error_t>;
  flash::file f = open_file(p, m, {}, eng);
  if ( !f.valid() ) [[unlikely]]
    return Ret{ io::error_t(f.raw_fd()) };
  if constexpr ( micron::is_void_v<micron::invoke_result_t<Fn, flash::file &>> ) {
    micron::forward<Fn>(fn)(f);
    return Ret{ unit_t{} };
  } else {
    return Ret{ micron::forward<Fn>(fn)(f) };
  }
}

template<typename Fn>
  requires micron::invocable<Fn, flash::file &>
auto
with_file(const io::path_t &p, Fn &&fn, engine &eng = default_engine())
{
  return with_file(p, modes::read, micron::forward<Fn>(fn), eng);
}

template<typename T = micron::string, typename Fn>
  requires(micron::is_invocable_v<Fn, T &&> && micron::distinct<__unit_if_void_t<micron::invoke_result_t<Fn, T &&>>, io::error_t>)
auto
map_files(const micron::vector<io::path_t> &paths, Fn &&fn, engine &eng = default_engine())
    -> micron::vector<micron::option<__unit_if_void_t<micron::invoke_result_t<Fn, T &&>>, io::error_t>>
{
  using R = __unit_if_void_t<micron::invoke_result_t<Fn, T &&>>;
  using Opt = micron::option<R, io::error_t>;
  micron::vector<Opt> out;
  auto loaded = read_files<T>(paths, eng);
  out.reserve(loaded.size());
  for ( usize i = 0; i < loaded.size(); i++ ) {
    if ( loaded[i].is_second() ) {
      out.push_back(Opt{ loaded[i].template cast<io::error_t>() });
      continue;
    }
    if constexpr ( micron::is_void_v<micron::invoke_result_t<Fn, T &&>> ) {
      fn(micron::move(loaded[i].template cast<T>()));
      out.push_back(Opt{ unit_t{} });
    } else {
      out.push_back(Opt{ fn(micron::move(loaded[i].template cast<T>())) });
    }
  }
  return out;
}

template<typename T = micron::string, typename R, typename Fn>
  requires(micron::distinct<R, io::error_t> && micron::is_invocable_v<Fn, R &&, const T &>)
auto
fold_files(const micron::vector<io::path_t> &paths, R init, Fn &&fn, engine &eng = default_engine()) -> micron::option<R, io::error_t>
{
  using Ret = micron::option<R, io::error_t>;
  auto loaded = read_files<T>(paths, eng);
  R acc = micron::move(init);
  for ( usize i = 0; i < loaded.size(); i++ ) {
    if ( loaded[i].is_second() ) return Ret{ loaded[i].template cast<io::error_t>() };
    acc = fn(micron::move(acc), loaded[i].template cast<T>());
  }
  return Ret{ micron::move(acc) };
}

template<typename Fn>
  requires requires(flash::file &f, Fn &&fn) { f.modify(micron::forward<Fn>(fn)); }
max_t
modify(const io::path_t &p, Fn &&fn, engine &eng = default_engine())
{
  flash::file f = open_file(p, modes::readwrite, {}, eng);
  if ( !f.valid() ) [[unlikely]]
    return f.raw_fd();
  return f.modify(micron::forward<Fn>(fn));
}

inline auto
write_file_c(io::path_t p)
{
  return [p = micron::move(p)](const auto &c) { return flash::write_file(p, c); };
}

inline auto
append_file_c(io::path_t p)
{
  return [p = micron::move(p)](const auto &c) { return flash::append_file(p, c); };
}

template<typename T = micron::string>
auto
read_file_c()
{
  return [](const io::path_t &p) { return flash::read_file<T>(p); };
}

template<typename Fn>
  requires fn_deducible<Fn>
auto
modify_c(Fn &&fn)
{
  return [fn = micron::forward<Fn>(fn)](const io::path_t &p) mutable { return flash::modify(p, fn); };
}

};      // namespace flash
};      // namespace io
};      // namespace micron
