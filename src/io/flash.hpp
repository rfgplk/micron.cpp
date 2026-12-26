//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"
#include "../kernel.hpp"
#include "../memory_block.hpp"
#include "../pointer.hpp"
#include "../sum.hpp"
#include "../type_traits.hpp"
#include "../vector/vector.hpp"

#include "../linux/sys/stat.hpp"
#include "../linux/sys/uring.hpp"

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

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// capability tier

enum class tier : u8 {
  none,          // ring dead -> every op returns -error::bad_syscall
  plumbing,      // 5.1-5.5: readv/writev/fsync/fixed only; path-level surface unavailable
  basic,         // 5.6+: op_read/write/openat/close/statx/fallocate/...; 2-submission path ops
  fixed          // 5.19+: sparse fixed-file table -> 1-submission whole-file chains
};

inline constexpr u32 auto_slots = 0xffffffffu;

//   bits 63..56  tag   1=oneshot 2=wave 3=chain 0xfe=reclaim(always ignored)
//   bits 55..40  gen   wave generation, bumped per wave -- wave N-1 leakage cannot count in wave N
//   bits 39..16  slot  per-wave item index (addresses 16M items; waves are ring-depth capped)
//   bits 15.. 8  step  0=statx 1=open 2=read 3=write 4=fsync 5=close

namespace __ud
{
inline constexpr u8 tag_oneshot = 1;
inline constexpr u8 tag_wave = 2;
inline constexpr u8 tag_chain = 3;
inline constexpr u8 tag_reclaim = 0xfe;

[[gnu::always_inline]] inline constexpr u64
oneshot(u64 seq) noexcept
{
  return (static_cast<u64>(tag_oneshot) << 56) | (seq & 0x00ffffffffffffffull);
}

[[gnu::always_inline]] inline constexpr u64
wave(u16 gen, u32 slot, u8 step) noexcept
{
  return (static_cast<u64>(tag_wave) << 56) | (static_cast<u64>(gen) << 40) | (static_cast<u64>(slot & 0xffffffu) << 16)
         | (static_cast<u64>(step) << 8);
}

[[gnu::always_inline]] inline constexpr u64
chain_at(u16 gen, u32 idx) noexcept
{
  return (static_cast<u64>(tag_chain) << 56) | (static_cast<u64>(gen) << 40) | (static_cast<u64>(idx & 0xffffffu) << 16);
}

inline constexpr u64 reclaim = static_cast<u64>(tag_reclaim) << 56;

[[gnu::always_inline]] inline constexpr u8
tag_of(u64 ud) noexcept
{
  return static_cast<u8>(ud >> 56);
}

[[gnu::always_inline]] inline constexpr u16
gen_of(u64 ud) noexcept
{
  return static_cast<u16>((ud >> 40) & 0xffffu);
}

[[gnu::always_inline]] inline constexpr u32
slot_of(u64 ud) noexcept
{
  return static_cast<u32>((ud >> 16) & 0xffffffu);
}

[[gnu::always_inline]] inline constexpr u8
step_of(u64 ud) noexcept
{
  return static_cast<u8>((ud >> 8) & 0xffu);
}

// step ids
inline constexpr u8 st_statx = 0;
inline constexpr u8 st_open = 1;
inline constexpr u8 st_read = 2;
inline constexpr u8 st_write = 3;
inline constexpr u8 st_fsync = 4;
inline constexpr u8 st_close = 5;
};      // namespace __ud

// tunables; aggregate with defaults (open_opts style)
struct engine_opts {
  u32 entries = 256;        // sq depth (kernel gives cq = 2x)
  bool sqpoll = false;      // opt-in kernel poll thread (burns a core); rarely useful for sync-completing flash
  u32 sqpoll_idle_ms = 100;
  bool iopoll = false;                    // OPT-IN: dedicated O_DIRECT engines only
  u32 fixed_bufs = 8;                     // fixed-buffer slab count (0 = no pool; max 64)
  usize fixed_buf_size = 256 * 1024;      // slab size (page-aligned)
  u32 fixed_files = auto_slots;           // sparse fixed-file table size (auto_slots = entries; 0 = disabled; max 256)
  bool register_ring = true;              // register the ring fd when >=5.18
};

// not thread safe
class engine
{
  uring::ring __r;
  byte *__pool = nullptr;      // fixed-buffer slab backing (page-aligned, mmap'd)
  usize __pool_len = 0;
  u64 __buf_free = 0;                    // free-slot bitmap over pool slabs
  u64 __file_free[4]{ 0, 0, 0, 0 };      // free-slot bitmap over the fixed-file table (<=256 slots)
  u32 __nbufs = 0, __nfiles = 0;
  usize __buf_sz = 0;
  u64 __seq = 0;            // internal user_data sequencer
  u16 __gen = 0;            // wave generation
  u32 __pool_want = 0;      // configured pool geometry; the slab is allocated on first use
  usize __pool_want_sz = 0;
  tier __tier = tier::none;
  u64 __epoch = 0;
  micron::ptr<micron::vector<uring::cqe>> __deferred;
  usize __first = 0;

  void
  __free_pool() noexcept
  {
    if ( __pool != nullptr ) micron::munmap(micron::ptr_cast<addr_t *>(__pool), __pool_len);
    __pool = nullptr;
    __pool_len = 0;
  }

  static u32
  __setup_flags(const engine_opts &o) noexcept
  {
    u32 f = 0;
    if ( o.sqpoll ) {
      f |= uring::setup_sqpoll;
    } else {
      if ( kernel::has(kernel::feature::uring_single_issuer) && kernel::has(kernel::feature::uring_defer_taskrun) )
        f |= uring::setup_single_issuer | uring::setup_defer_taskrun;
      else if ( kernel::has(kernel::feature::uring_coop_taskrun) )
        f |= uring::setup_coop_taskrun;
    }
    if ( o.iopoll ) f |= uring::setup_iopoll;
    return f;
  }

public:
  engine(const engine &) = delete;
  engine &operator=(const engine &) = delete;
  engine(engine &&) = delete;
  engine &operator=(engine &&) = delete;

  engine() noexcept = default;

  explicit engine(const engine_opts &o) noexcept { init(o); }

  ~engine() { shutdown(); }

  i32
  init(const engine_opts &o = {}) noexcept
  {
    if ( __r.live() ) return 0;
    const u32 nb = o.fixed_bufs > 64 ? 64 : o.fixed_bufs;
    if ( nb && o.fixed_buf_size > __SIZE_MAX__ / nb ) return -error::overflow;
    uring::params p{};
    p.flags = __setup_flags(o);
    if ( o.sqpoll ) p.sq_thread_idle = o.sqpoll_idle_ms;
    int rc = __r.init_best(o.entries, p);
    if ( rc != 0 ) {
      __tier = tier::none;
      return rc;
    }
    __tier = kernel::has(kernel::feature::uring_op_read) ? tier::basic : tier::plumbing;

    if ( o.register_ring && kernel::has(kernel::feature::uring_reg_ring_fd) ) (void)__r.register_ring_fd();

    __pool_want = nb;
    __pool_want_sz = o.fixed_buf_size;
    if ( __pool_want_sz == 0 ) __pool_want = 0;

    if ( __tier == tier::basic && o.fixed_files != 0 && kernel::has(kernel::feature::uring_files_sparse) ) {
      u32 nf = o.fixed_files == auto_slots ? o.entries : o.fixed_files;
      if ( nf > 256 ) nf = 256;
      if ( __r.register_files_sparse(nf) == 0 ) {
        __nfiles = nf;
        for ( u32 i = 0; i < nf; i++ ) __file_free[i >> 6] |= 1ull << (i & 63);
        __tier = tier::fixed;
      }
    }
    return 0;
  }

  void
  shutdown() noexcept
  {
    if ( __r.live() ) {
      if ( __nbufs ) (void)__r.unregister_buffers();
      if ( __nfiles ) (void)__r.unregister_files();
      (void)__r.unregister_ring_fd();
      __r.shutdown();
    }
    __free_pool();
    ++__epoch;
    __deferred.clear();
    __first = 0;
    __r.to_submit = 0;
    for ( auto &word : __file_free ) word = 0;
    __pool_want = 0;
    __pool_want_sz = __buf_sz = 0;
    __nbufs = __nfiles = 0;
    __buf_free = 0;
    __tier = tier::none;
  }

  [[nodiscard]] bool
  live() const noexcept
  {
    return __r.live();
  }

  [[nodiscard]] u64
  epoch() const noexcept
  {
    return __epoch;
  }

  [[nodiscard]] tier
  level() const noexcept
  {
    return __tier;
  }

  uring::ring &
  ring() noexcept
  {
    return __r;
  }

  [[nodiscard]] uring::sqe *
  sqe() noexcept
  {
    if ( !__r.live() ) [[unlikely]]
      return nullptr;
    uring::sqe *s = __r.get_sqe();
    if ( s == nullptr ) [[unlikely]] {
      (void)__r.enter(0);
      s = __r.get_sqe();
    }
    return s;
  }

  [[nodiscard]] uring::sqe *
  stage(u32 k) noexcept
  {
    if ( !__r.live() ) [[unlikely]]
      return nullptr;
    return __r.peek_sqe(k);
  }

  [[gnu::always_inline]] void
  publish(u32 n) noexcept
  {
    if ( n && n <= sq_room() ) __r.advance_sq(n);
  }

  [[nodiscard]] u32
  sq_room() const noexcept
  {
    return __r.live() ? __r.sq_space_left() : 0;
  }

  [[nodiscard]] u16
  next_gen() noexcept
  {
    return ++__gen;
  }

  [[gnu::always_inline]] void
  advance() noexcept
  {
    if ( __r.live() ) __r.advance_sq();
  }

  [[gnu::always_inline]] i32
  submit() noexcept
  {
    return __r.live() ? static_cast<i32>(__r.submit()) : -error::bad_syscall;
  }

  [[gnu::always_inline]] i32
  submit_wait(u32 n) noexcept
  {
    if ( !__r.live() ) return -error::bad_syscall;
    const usize queued = __deferred ? __deferred->size() - __first : 0;
    return static_cast<i32>(__r.submit_and_wait(queued < n ? n - static_cast<u32>(queued) : 0));
  }

  [[nodiscard]] u64
  next_seq() noexcept
  {
    return __ud::oneshot(++__seq);
  }

  // Synchronous work and queue_* may share a ring. Preserve completions
  // belonging to the caller until reap(), wait() or drain() takes them.
  void
  defer(const uring::cqe &c)
  {
    if ( !__deferred ) __deferred = micron::ptr<micron::vector<uring::cqe>>(micron::vector<uring::cqe>{});
    __deferred->push_back(c);
  }

  bool
  take(uring::cqe &c) noexcept
  {
    if ( !__deferred || __first == __deferred->size() ) return false;
    c = (*__deferred)[__first++];
    if ( __first == __deferred->size() ) {
      __deferred->fast_clear();
      __first = 0;
    }
    return true;
  }

  i32
  await(u64 ud) noexcept
  {
    if ( !live() ) return -error::bad_syscall;
    for ( ;; ) {
      uring::cqe c{};
      int rc = __r.wait_cqe(&c);
      if ( rc == -error::interrupted ) continue;
      if ( rc < 0 ) {
        shutdown();      // never resubmit a request after its buffer expired
        return rc;
      }
      if ( c.user_data == ud ) return c.res;
      defer(c);
    }
  }

  [[nodiscard]] bool
  has_pool() const noexcept
  {
    return __nbufs != 0 || __pool_want != 0;
  }

  [[nodiscard]] usize
  pool_slab_size() const noexcept
  {
    return __nbufs != 0 ? __buf_sz : __pool_want_sz;
  }

  [[nodiscard]] u32
  nbufs() const noexcept
  {
    return __nbufs != 0 ? __nbufs : __pool_want;
  }

  [[gnu::noinline]] bool
  __realise_pool() noexcept
  {
    if ( __nbufs != 0 ) return true;
    if ( __pool_want == 0 || __pool_want_sz == 0 || !__r.live() ) return false;
    const u32 nb = __pool_want;
    const usize total = static_cast<usize>(nb) * __pool_want_sz;
    void *p = micron::mmap(nullptr, total, prot_read | prot_write, map_private | map_anonymous, -1, 0);
    if ( uring::ring::__map_failed(p) ) {
      __pool_want = 0;
      return false;
    }
    __pool = reinterpret_cast<byte *>(p);
    __pool_len = total;
    micron::vector<uring::iovec> iov;
    iov.reserve(nb);
    for ( u32 i = 0; i < nb; i++ ) iov.push_back(uring::iovec{ __pool + static_cast<usize>(i) * __pool_want_sz, __pool_want_sz });
    if ( __r.register_buffers(iov.data(), nb) != 0 ) {
      __free_pool();
      __pool_want = 0;
      return false;
    }
    __nbufs = nb;
    __buf_sz = __pool_want_sz;
    __buf_free = nb >= 64 ? ~0ull : ((1ull << nb) - 1);
    return true;
  }

  i32
  acquire_buf(byte *&out, usize &cap, u16 &index) noexcept
  {
    if ( __nbufs == 0 ) [[unlikely]] {
      if ( !__realise_pool() ) return -error::try_again;
    }
    if ( __buf_free == 0 ) return -error::try_again;
    u32 i = static_cast<u32>(__builtin_ctzll(__buf_free));
    __buf_free &= ~(1ull << i);
    out = __pool + static_cast<usize>(i) * __buf_sz;
    cap = __buf_sz;
    index = static_cast<u16>(i);
    return 0;
  }

  void
  release_buf(u16 index) noexcept
  {
    if ( index < __nbufs ) __buf_free |= 1ull << index;
  }

  [[nodiscard]] bool
  has_file_slots() const noexcept
  {
    return __nfiles != 0;
  }

  i32
  acquire_slot() noexcept
  {
    for ( u32 w = 0; w < 4; w++ ) {
      if ( __file_free[w] == 0 ) continue;
      u32 b = static_cast<u32>(__builtin_ctzll(__file_free[w]));
      __file_free[w] &= ~(1ull << b);
      return static_cast<i32>(w * 64 + b);
    }
    return -error::try_again;
  }

  void
  release_slot(u32 slot) noexcept
  {
    if ( slot < __nfiles ) __file_free[slot >> 6] |= 1ull << (slot & 63);
  }
};

[[gnu::noinline]] inline engine &
default_engine() noexcept
{
  static thread_local engine __e{ engine_opts{} };
  return __e;
}

struct pool_buf {
  byte *data = nullptr;
  usize cap = 0;
  u16 index = 0;
  engine *__e = nullptr;
  u64 __epoch = 0;

  pool_buf() = default;
  pool_buf(const pool_buf &) = delete;
  pool_buf &operator=(const pool_buf &) = delete;

  pool_buf(pool_buf &&o) noexcept : data(o.data), cap(o.cap), index(o.index), __e(o.__e), __epoch(o.__epoch)
  {
    o.__e = nullptr;
    o.data = nullptr;
  }

  pool_buf &
  operator=(pool_buf &&o) noexcept
  {
    if ( this != &o ) {
      if ( valid() ) __e->release_buf(index);
      data = o.data;
      cap = o.cap;
      index = o.index;
      __e = o.__e;
      __epoch = o.__epoch;
      o.__e = nullptr;
      o.data = nullptr;
    }
    return *this;
  }

  ~pool_buf()
  {
    if ( valid() ) __e->release_buf(index);
  }

  [[nodiscard]] bool
  valid() const noexcept
  {
    return __e && __e->live() && __e->epoch() == __epoch;
  }
};

inline micron::option<pool_buf, io::error_t>
acquire_buf(engine &eng = default_engine())
{
  pool_buf b;
  byte *d = nullptr;
  usize cap = 0;
  u16 idx = 0;
  i32 e = eng.acquire_buf(d, cap, idx);
  if ( e < 0 ) return micron::option<pool_buf, io::error_t>{ io::error_t(e) };
  b.data = d;
  b.cap = cap;
  b.index = idx;
  b.__e = &eng;
  b.__epoch = eng.epoch();
  return micron::option<pool_buf, io::error_t>{ micron::move(b) };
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
    uring::sqe *s = eng.sqe();
    if ( s == nullptr ) [[unlikely]]
      return done ? static_cast<max_t>(done) : -error::bad_syscall;
    u64 at = positional ? off + done : static_cast<u64>(-1);
    if constexpr ( Write )
      uring::prep_write(s, fd, p + done, chunk, at);
    else
      uring::prep_read(s, fd, p + done, chunk, at);
    u64 ud = eng.next_seq();
    s->user_data = ud;
    eng.advance();
    i32 r = eng.await(ud);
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

struct __bslot {
  i32 fd = -1;
  i32 err = 0;
  u64 want = 0;
  u64 done = 0;
};

[[gnu::always_inline]] inline u32
__batch_window(engine &eng, usize remaining) noexcept
{
  u32 w = eng.ring().__sq_entries;
  w = w > 8 ? w - 8 : 1;
  if ( w > 64 ) w = 64;
  if ( static_cast<usize>(w) < remaining ) return w ? w : 1;
  return remaining ? static_cast<u32>(remaining) : 1;
}

template<typename Dispatch>
inline i32
__run_wave(engine &eng, u8 tag, u16 gen, u32 expect, Dispatch &&d) noexcept
{
  uring::ring &r = eng.ring();
  if ( expect == 0 ) return 0;

  while ( expect ) {
    uring::cqe c{};
    const int rc = r.wait_cqe(&c);
    if ( rc == -error::interrupted ) continue;
    if ( rc < 0 ) {
      eng.shutdown();
      return rc;
    }
    if ( __ud::tag_of(c.user_data) != tag || __ud::gen_of(c.user_data) != gen ) {
      eng.defer(c);
      continue;
    }
    d(__ud::slot_of(c.user_data), __ud::step_of(c.user_data), c.res);
    --expect;
  }
  return 0;
}

template<typename Fill, typename Dispatch>
inline u32
__stage_and_run(engine &eng, u32 count, u8 step, Fill &&fill, Dispatch &&d) noexcept
{
  const u16 gen = eng.next_gen();
  if ( eng.sq_room() < count && eng.live() ) (void)eng.submit();
  const u32 room = eng.sq_room();
  u32 staged = 0;
  for ( u32 i = 0; i < count && staged < room; i++ ) {
    uring::sqe *s = eng.stage(staged);
    if ( s == nullptr ) break;
    if ( !fill(s, i) ) continue;
    s->user_data = __ud::wave(gen, i, step);
    staged++;
  }
  if ( staged == 0 ) return 0;
  eng.publish(staged);
  if ( __run_wave(eng, __ud::tag_wave, gen, staged, d) < 0 ) return 0;
  return staged;
}
};      // namespace __impl

template<typename T>
max_t
read(i32 fd, T *buf, usize cnt, engine &eng = default_engine())
{
  if ( cnt > __SIZE_MAX__ / sizeof(T) ) return -error::overflow;
  return __impl::__rw<false>(eng, fd, buf, cnt * sizeof(T), static_cast<u64>(-1));
}

template<typename T>
max_t
read(fd_t fd, T *buf, usize cnt, engine &eng = default_engine())
{
  if ( cnt > __SIZE_MAX__ / sizeof(T) ) return -error::overflow;
  return __impl::__rw<false>(eng, fd.fd, buf, cnt * sizeof(T), static_cast<u64>(-1));
}

template<typename T>
max_t
pread(i32 fd, T *buf, usize cnt, u64 off, engine &eng = default_engine())
{
  if ( cnt > __SIZE_MAX__ / sizeof(T) ) return -error::overflow;
  if ( off > __INT64_MAX__ ) return -error::invalid_arg;
  return __impl::__rw<false>(eng, fd, buf, cnt * sizeof(T), off);
}

template<typename T>
max_t
pread(fd_t fd, T *buf, usize cnt, u64 off, engine &eng = default_engine())
{
  if ( cnt > __SIZE_MAX__ / sizeof(T) ) return -error::overflow;
  return flash::pread(fd.fd, buf, cnt, off, eng);
}

template<typename T = byte>
max_t
write(i32 fd, const T *buf, usize cnt, engine &eng = default_engine())
{
  if ( cnt > __SIZE_MAX__ / sizeof(T) ) return -error::overflow;
  return __impl::__rw<true>(eng, fd, const_cast<T *>(buf), cnt * sizeof(T), static_cast<u64>(-1));
}

template<typename T = byte>
max_t
write(fd_t fd, const T *buf, usize cnt, engine &eng = default_engine())
{
  if ( cnt > __SIZE_MAX__ / sizeof(T) ) return -error::overflow;
  return __impl::__rw<true>(eng, fd.fd, const_cast<T *>(buf), cnt * sizeof(T), static_cast<u64>(-1));
}

template<typename T = byte>
max_t
pwrite(i32 fd, const T *buf, usize cnt, u64 off, engine &eng = default_engine())
{
  if ( cnt > __SIZE_MAX__ / sizeof(T) ) return -error::overflow;
  if ( off > __INT64_MAX__ ) return -error::invalid_arg;
  return __impl::__rw<true>(eng, fd, const_cast<T *>(buf), cnt * sizeof(T), off);
}

template<typename T = byte>
max_t
pwrite(fd_t fd, const T *buf, usize cnt, u64 off, engine &eng = default_engine())
{
  if ( cnt > __SIZE_MAX__ / sizeof(T) ) return -error::overflow;
  return flash::pwrite(fd.fd, buf, cnt, off, eng);
}

template<typename Fill>
inline max_t
__oneshot(engine &eng, Fill &&fill) noexcept
{
  if ( i32 e = __impl::__guard(eng) ) [[unlikely]]
    return e;
  uring::sqe *s = eng.sqe();
  if ( s == nullptr ) [[unlikely]]
    return -error::bad_syscall;
  fill(s);
  u64 ud = eng.next_seq();
  s->user_data = ud;
  eng.advance();
  return eng.await(ud);
}

inline max_t
fsync(i32 fd, engine &eng = default_engine())
{
  return __oneshot(eng, [fd](uring::sqe *s) { uring::prep_fsync(s, fd); });
}

inline max_t
fsync(fd_t fd, engine &eng = default_engine())
{
  return fsync(fd.fd, eng);
}

inline max_t
fdatasync(i32 fd, engine &eng = default_engine())
{
  return __oneshot(eng, [fd](uring::sqe *s) { uring::prep_fsync(s, fd, uring::fsync_datasync); });
}

inline max_t
fdatasync(fd_t fd, engine &eng = default_engine())
{
  return fdatasync(fd.fd, eng);
}

inline max_t
fallocate(i32 fd, i32 mode, u64 off, u64 len, engine &eng = default_engine())
{
  return __oneshot(eng, [=](uring::sqe *s) { uring::prep_fallocate(s, fd, mode, off, len); });
}

inline max_t
ftruncate(i32 fd, u64 len, engine &eng = default_engine())
{
  if ( !kernel::has(kernel::feature::uring_ftruncate) ) return -error::bad_syscall;
  return __oneshot(eng, [=](uring::sqe *s) { uring::prep_ftruncate(s, fd, len); });
}

inline max_t
fadvise(i32 fd, u64 off, u64 len, i32 advice, engine &eng = default_engine())
{
  if ( off > __INT64_MAX__ || len > __INT64_MAX__ - off ) return -error::invalid_arg;
  do {
    const u32 chunk = len > __impl::__max_chunk ? __impl::__max_chunk : static_cast<u32>(len);
    const max_t r = __oneshot(eng, [=](uring::sqe *s) { uring::prep_fadvise(s, fd, off, chunk, advice); });
    if ( r < 0 ) return r;
    off += chunk;
    len -= chunk;
  } while ( len );
  return 0;
}

inline max_t
statx(i32 fd, posix::statx_t &out, engine &eng = default_engine())
{
  if ( !kernel::has(kernel::feature::uring_op_read) ) return -error::bad_syscall;
  return __oneshot(eng, [fd, &out](uring::sqe *s) { uring::prep_statx(s, fd, "", posix::at_empty_path, posix::statx_basic_stats, &out); });
}

inline max_t
read_fixed(i32 fd, pool_buf &b, usize cnt, u64 off, engine &eng = default_engine())
{
  if ( !b.valid() || b.__e != &eng || cnt > b.cap || cnt > __UINT32_MAX__ ) return -error::invalid_arg;
  u16 idx = b.index;
  return __oneshot(eng, [=, &b](uring::sqe *s) { uring::prep_read_fixed(s, fd, b.data, static_cast<u32>(cnt), off, idx); });
}

inline max_t
write_fixed(i32 fd, const pool_buf &b, usize cnt, u64 off, engine &eng = default_engine())
{
  if ( !b.valid() || b.__e != &eng || cnt > b.cap || cnt > __UINT32_MAX__ ) return -error::invalid_arg;
  u16 idx = b.index;
  return __oneshot(eng, [=, &b](uring::sqe *s) { uring::prep_write_fixed(s, fd, b.data, static_cast<u32>(cnt), off, idx); });
}

inline i32
queue_read(engine &eng, i32 fd, void *buf, u32 n, u64 off, u64 user_data, u8 sqe_flags = 0)
{
  if ( i32 e = __impl::__guard(eng) ) [[unlikely]]
    return e;
  uring::sqe *s = eng.sqe();
  if ( s == nullptr ) [[unlikely]]
    return -error::bad_syscall;
  uring::prep_read(s, fd, buf, n, off);
  s->flags |= sqe_flags;
  s->user_data = user_data;
  eng.advance();
  return 0;
}

inline i32
queue_write(engine &eng, i32 fd, const void *buf, u32 n, u64 off, u64 user_data, u8 sqe_flags = 0)
{
  if ( i32 e = __impl::__guard(eng) ) [[unlikely]]
    return e;
  uring::sqe *s = eng.sqe();
  if ( s == nullptr ) [[unlikely]]
    return -error::bad_syscall;
  uring::prep_write(s, fd, buf, n, off);
  s->flags |= sqe_flags;
  s->user_data = user_data;
  eng.advance();
  return 0;
}

inline i32
queue_fsync(engine &eng, i32 fd, u64 user_data, u8 sqe_flags = 0)
{
  if ( i32 e = __impl::__guard(eng) ) [[unlikely]]
    return e;
  uring::sqe *s = eng.sqe();
  if ( s == nullptr ) [[unlikely]]
    return -error::bad_syscall;
  uring::prep_fsync(s, fd);
  s->flags |= sqe_flags;
  s->user_data = user_data;
  eng.advance();
  return 0;
}

inline i32
queue_statx(engine &eng, const char *path, posix::statx_t *out, u64 user_data, u8 sqe_flags = 0)
{
  if ( i32 e = __impl::__guard(eng) ) [[unlikely]]
    return e;
  uring::sqe *s = eng.sqe();
  if ( s == nullptr ) [[unlikely]]
    return -error::bad_syscall;
  uring::prep_statx(s, posix::at_fdcwd, path, 0, posix::statx_basic_stats, out);
  s->flags |= sqe_flags;
  s->user_data = user_data;
  eng.advance();
  return 0;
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
reap(engine &eng, uring::cqe &out) noexcept
{
  return eng.live() && (eng.take(out) || eng.ring().peek_cqe(&out));
}

inline i32
wait(engine &eng, uring::cqe &out) noexcept
{
  if ( i32 e = __impl::__guard(eng) ) [[unlikely]]
    return e;
  return eng.take(out) ? 0 : eng.ring().wait_cqe(&out);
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
    uring::cqe c{};
    int rc = wait(eng, c);
    if ( rc < 0 ) return rc;
    fn(c.user_data, c.res);
    got++;
  }
  return 0;
}

inline constexpr usize chain_max = 8;

class chain
{
  engine &__e;
  i32 __res[chain_max];
  u8 __tag[chain_max];
  u32 __n = 0;
  i32 __slot = -1;
  i32 __build_err = 0;
  u16 __gen = 0;
  uring::sqe *__prev = nullptr;
  uring::sqe __ops[chain_max];
  char __path[posix::path_max];
  u64 __epoch;
  bool __ran = false;

  uring::sqe *
  __next(u8 tag) noexcept
  {
    if ( __build_err != 0 ) return nullptr;
    if ( __ran || __n >= chain_max ) {
      __build_err = -error::invalid_arg;
      return nullptr;
    }
    uring::sqe *s = &__ops[__n];
    if ( __prev != nullptr ) __prev->flags |= uring::sqe_io_link;
    __tag[__n] = tag;
    __prev = s;
    return s;
  }

public:
  explicit chain(engine &eng = default_engine()) noexcept : __e(eng), __epoch(eng.epoch())
  {
    for ( usize i = 0; i < chain_max; i++ ) {
      __res[i] = -1;
      __tag[i] = 0;
    }
    if ( !eng.live() ) __build_err = -error::bad_syscall;
    __gen = eng.next_gen();
  }

  chain(const chain &) = delete;
  chain &operator=(const chain &) = delete;

  ~chain()
  {
    if ( __slot >= 0 && __epoch == __e.epoch() ) __e.release_slot(static_cast<u32>(__slot));
  }

  chain &
  open(const char *path, i32 flags, u32 mode = posix::mode_file) noexcept
  {
    if ( __build_err != 0 ) return *this;
    if ( __ran || __slot >= 0 || !path ) {
      __build_err = -error::invalid_arg;
      return *this;
    }
    const usize len = micron::strlen(path);
    if ( len >= sizeof(__path) ) {
      __build_err = -error::name_too_long;
      return *this;
    }
    micron::bytecpy(__path, path, len + 1);
    if ( __e.level() != tier::fixed ) {
      __build_err = -error::bad_syscall;
      return *this;
    }
    i32 slot = __e.acquire_slot();
    if ( slot < 0 ) {
      __build_err = -error::try_again;
      return *this;
    }
    __slot = slot;
    uring::sqe *s = __next(1);
    if ( s == nullptr ) return *this;
    uring::prep_openat_direct(s, posix::at_fdcwd, __path, static_cast<u32>(flags), mode, static_cast<u32>(slot));
    s->user_data = __ud::chain_at(__gen, __n);
    __n++;
    return *this;
  }

  chain &
  read(void *buf, u32 n, u64 off) noexcept
  {
    if ( __slot < 0 ) {
      if ( __build_err == 0 ) __build_err = -error::bad_syscall;
      return *this;
    }
    uring::sqe *s = __next(0);
    if ( s == nullptr ) return *this;
    uring::prep_read(s, __slot, buf, n, off);
    uring::sqe_set_fixed_file(s);
    s->user_data = __ud::chain_at(__gen, __n);
    __n++;
    return *this;
  }

  chain &
  read(i32 fd, void *buf, u32 n, u64 off) noexcept
  {
    uring::sqe *s = __next(0);
    if ( s == nullptr ) return *this;
    uring::prep_read(s, fd, buf, n, off);
    s->user_data = __ud::chain_at(__gen, __n);
    __n++;
    return *this;
  }

  chain &
  write(const void *buf, u32 n, u64 off) noexcept
  {
    if ( __slot < 0 ) {
      if ( __build_err == 0 ) __build_err = -error::bad_syscall;
      return *this;
    }
    uring::sqe *s = __next(0);
    if ( s == nullptr ) return *this;
    uring::prep_write(s, __slot, buf, n, off);
    uring::sqe_set_fixed_file(s);
    s->user_data = __ud::chain_at(__gen, __n);
    __n++;
    return *this;
  }

  chain &
  write(i32 fd, const void *buf, u32 n, u64 off) noexcept
  {
    uring::sqe *s = __next(0);
    if ( s == nullptr ) return *this;
    uring::prep_write(s, fd, buf, n, off);
    s->user_data = __ud::chain_at(__gen, __n);
    __n++;
    return *this;
  }

  chain &
  fsync() noexcept
  {
    if ( __slot < 0 ) {
      if ( __build_err == 0 ) __build_err = -error::bad_syscall;
      return *this;
    }
    uring::sqe *s = __next(0);
    if ( s == nullptr ) return *this;
    uring::prep_fsync(s, __slot);
    uring::sqe_set_fixed_file(s);
    s->user_data = __ud::chain_at(__gen, __n);
    __n++;
    return *this;
  }

  chain &
  fsync(i32 fd) noexcept
  {
    uring::sqe *s = __next(0);
    if ( s == nullptr ) return *this;
    uring::prep_fsync(s, fd);
    s->user_data = __ud::chain_at(__gen, __n);
    __n++;
    return *this;
  }

  chain &
  close() noexcept
  {
    if ( __slot < 0 ) {
      if ( __build_err == 0 ) __build_err = -error::bad_syscall;
      return *this;
    }
    uring::sqe *s = __next(2);
    if ( s == nullptr ) return *this;
    uring::prep_close_direct(s, static_cast<u32>(__slot));
    s->user_data = __ud::chain_at(__gen, __n);
    __n++;
    return *this;
  }

  chain &
  close(i32 fd) noexcept
  {
    uring::sqe *s = __next(0);
    if ( s == nullptr ) return *this;
    uring::prep_close(s, fd);
    s->user_data = __ud::chain_at(__gen, __n);
    __n++;
    return *this;
  }

  i32
  run() noexcept
  {

    if ( __build_err != 0 ) return __build_err;
    if ( i32 e = __impl::__guard(__e) ) [[unlikely]]
      return e;
    if ( __n == 0 ) return 0;

    if ( __ran || __epoch != __e.epoch() ) return -error::invalid_arg;
    if ( __e.sq_room() < __n ) (void)__e.submit();
    if ( __e.sq_room() < __n ) return -error::try_again;
    for ( u32 i = 0; i < __n; ++i ) *__e.stage(i) = __ops[i];
    __ran = true;
    __e.publish(__n);

    u32 done = 0;
    bool open_ok = false;
    const i32 rc = __impl::__run_wave(__e, __ud::tag_chain, __gen, __n, [&](u32 idx, u8, i32 res) {
      if ( idx >= __n ) return;
      __res[idx] = res;
      done |= 1u << idx;
      if ( __tag[idx] == 1 && res >= 0 ) open_ok = true;
    });

    if ( rc < 0 ) return rc;
    i32 first_err = 0;
    for ( u32 i = 0; i < __n; i++ )
      if ( ((done >> i) & 1u) != 0 && __res[i] < 0 && __res[i] != -error::operation_canceled ) {
        first_err = __res[i];
        break;
      }

    if ( open_ok && __slot >= 0 ) {
      bool closed = false;
      for ( u32 i = 0; i < __n; i++ )
        if ( __tag[i] == 2 && __res[i] == 0 ) closed = true;
      if ( !closed ) {
        const i32 empty = -1;
        if ( __e.ring().register_files_update(static_cast<u32>(__slot), &empty, 1) != 1 ) {
          __slot = -1;      // cannot recycle a slot which may still be installed
          if ( !first_err ) first_err = -error::io_error;
        }
      }
    }
    if ( !first_err )
      for ( u32 i = 0; i < __n; ++i )
        if ( __res[i] < 0 ) return __res[i];
    return first_err;
  }

  [[nodiscard]] i32
  res(usize i) const noexcept
  {
    return i < __n ? __res[i] : -1;
  }

  [[nodiscard]] usize
  size() const noexcept
  {
    return __n;
  }
};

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

namespace __impl
{
template<typename T>
T
__empty_target()
{
  if constexpr ( micron::same_as<T, micron::buffer> )
    return T(0);
  else
    return T{};
}

template<typename F, typename T>
max_t
__read_remaining(F &f, T &out)
{
  constexpr usize width = sizeof(typename T::value_type);
  constexpr bool dynamic = requires(T t, usize n) { t.reserve(n); t.set_size(n); };
  constexpr bool block = micron::same_as<T, micron::buffer>;
  if ( !f.valid() ) return f.raw_fd();
  const max_t sz = f.size();
  if ( sz < 0 ) return sz;
  const u64 start = f.tell();
  const u64 want = static_cast<u64>(sz) > start ? static_cast<u64>(sz) - start : 0;
  if ( want > __SIZE_MAX__ - micron::page_size ) return -error::file_too_big;
  usize cap = want ? static_cast<usize>(want) : __probe_size;
  if constexpr ( !dynamic && !block ) {
    const usize elems = out.max_size() - (is_string<T> && out.max_size() ? 1u : 0u);
    cap = elems * width;
    if ( want > cap ) return -error::file_too_big;
  }
  usize got = 0;
  for ( ;; ) {
    if constexpr ( dynamic ) {
      out.reserve(cap / width + 1);
      out.set_size(cap / width);
      if ( out.size() < cap / width ) return -error::file_too_big;
    } else if constexpr ( block ) {
      out.resize(cap);
    }
    const max_t r = f.read(reinterpret_cast<byte *>(out.data()) + got, cap - got);
    if ( r < 0 ) return r;
    got += static_cast<usize>(r);
    if ( got < cap || want ) break;
    if constexpr ( !dynamic && !block ) {
      byte probe{};
      const max_t extra = f.read_at(start + got, &probe, 1);
      if ( extra < 0 ) return extra;
      if ( extra ) return -error::file_too_big;
      break;
    }
    if ( cap > __SIZE_MAX__ / 2 ) return -error::file_too_big;
    cap *= 2;
  }
  if ( got % width ) return -error::io_error;
  if constexpr ( requires(T t, usize n) { t.set_size(n); } ) out.set_size(got / width);
  if constexpr ( block )
    if ( got < out.size() ) micron::memset(out.data() + got, byte{ 0 }, out.size() - got);
  return static_cast<max_t>(got);
}
};      // namespace __impl

class file
{
  fd_t __handle{ -error::bad_file_number };
  engine *__eng = nullptr;
  u64 __cursor = 0;
  bool __append = false;
  micron::sstr<name_cap> fname;

  i32
  __check() const noexcept
  {
    if ( __handle.fd < 0 ) return __handle.fd;
    if ( __eng == nullptr || !__eng->live() ) return -error::bad_syscall;
    return 0;
  }

public:
  file() = default;

  file(const io::path_t &p, const modes m = modes::read, const open_opts &opts = {}, engine &eng = default_engine())
      : __eng(&eng), __append(m == modes::append || m == modes::appendread), fname(__short_name(p.c_str()))
  {
    if ( !eng.live() ) {
      __handle = fd_t{ -error::bad_syscall };
      return;
    }
    max_t r = __oneshot(eng, [&](uring::sqe *s) {
      uring::prep_openat(s, posix::at_fdcwd, p.c_str(), static_cast<u32>(compose_open_flags(m, opts)), opts.perms);
    });
    __handle = fd_t{ static_cast<i32>(r) };
  }

  file(fd_t adopt, const char *recorded_name, engine &eng = default_engine())
      : __handle(adopt), __eng(&eng), fname(__short_name(recorded_name))
  {
  }

  file(const file &) = delete;
  file &operator=(const file &) = delete;

  file(file &&o) noexcept : __handle(o.__handle), __eng(o.__eng), __cursor(o.__cursor), __append(o.__append), fname(o.fname)
  {
    o.__handle = fd_t{ -error::bad_file_number };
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
      __append = o.__append;
      fname = o.fname;
      o.__handle = fd_t{ -error::bad_file_number };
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
    if ( __append ) return flash::write(__handle.fd, static_cast<const byte *>(p), n, *__eng);
    max_t r = flash::pwrite(__handle.fd, static_cast<const byte *>(p), n, __cursor, *__eng);
    if ( r > 0 ) __cursor += static_cast<u64>(r);
    return r;
  }

  max_t
  write_at(u64 off, const void *p, usize n)
  {
    if ( i32 e = __check() ) [[unlikely]]
      return e;
    if ( __append ) return -error::invalid_arg;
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
    return write(static_cast<const void *>(lit), N && !lit[N - 1] ? N - 1 : N);
  }

  // Keep the bound for arrays, including literals with embedded NULs.
  template<typename P>
    requires(micron::is_same_v<P, const char *> || micron::is_same_v<P, char *>)
  max_t
  write(P cstr)
  {
    usize n = 0;
    if ( !cstr ) return -error::invalid_arg;
    while ( cstr[n] ) n++;
    return write(static_cast<const void *>(cstr), n);
  }

  template<typename T>
    requires(micron::is_trivially_copyable_v<T> && !is_string<T> && !is_iterable_container<T> && !micron::is_pointer_v<T>
             && !micron::is_array_v<T> && !fn_like<T>)
  max_t
  write(const T &obj)
  {
    if constexpr ( micron::is_null_pointer_v<T> ) return -error::invalid_arg;
    return write(static_cast<const void *>(micron::addressof(obj)), sizeof(T));
  }

  template<typename T>
    requires((is_string<T> || is_contiguous_container<T>) && micron::is_trivially_copyable_v<typename T::value_type>)
  T
  read()
  {
    T out = __impl::__empty_target<T>();
    if ( __impl::__read_remaining(*this, out) < 0 ) return __impl::__empty_target<T>();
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
  stat(posix::statx_t &out)
  {
    if ( i32 e = __check() ) [[unlikely]]
      return e;
    max_t r = flash::statx(__handle.fd, out, *__eng);
    return static_cast<i32>(r);
  }

  max_t
  size()
  {
    posix::statx_t sx{};
    i32 e = stat(sx);
    if ( e < 0 ) return e;
    return static_cast<max_t>(sx.stx_size);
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
    __cursor = 0;
    __handle = fd_t{ -error::bad_file_number };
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
    micron::string s;
    if ( max_t r = __impl::__read_remaining(*this, s); r < 0 )
      return micron::option<R, io::error_t>{ io::error_t(static_cast<i32>(r)) };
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
    const i32 flags = posix::fcntl(__handle.fd, posix::f_getfl);
    if ( flags < 0 ) return flags;
    if ( flags & posix::o_append ) return -error::invalid_arg;
    rewind();
    micron::string in;
    const max_t n = __impl::__read_remaining(*this, in);
    if ( n < 0 ) return n;
    if ( size() != n ) return -error::io_error;
    micron::string out = micron::forward<Fn>(fn)(micron::move(in));
    rewind();
    const max_t w = write(out);
    if ( w < 0 ) return w;
    if ( static_cast<usize>(w) != out.size() ) return -error::io_error;
    if ( w < n ) {
      if ( const i32 e = posix::ftruncate(__handle.fd, w) ) return e;
    }
    return w;
  }
};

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

  T out = __impl::__empty_target<T>();
  const max_t r = __impl::__read_remaining(f, out);
  if ( r < 0 ) return Ret{ io::error_t(static_cast<i32>(r)) };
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

  return __impl::__read_remaining(f, target);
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
  return __oneshot(eng, [&](uring::sqe *s) { uring::prep_unlinkat(s, posix::at_fdcwd, p.c_str(), 0); });
}

inline max_t
rename(const io::path_t &from, const io::path_t &to, engine &eng = default_engine())
{
  if ( !available(eng) || !kernel::has(kernel::feature::uring_renameat) ) return -error::bad_syscall;
  return __oneshot(eng, [&](uring::sqe *s) { uring::prep_renameat(s, posix::at_fdcwd, from.c_str(), posix::at_fdcwd, to.c_str()); });
}

inline max_t
mkdir(const io::path_t &p, u32 mode = posix::mode_dir, engine &eng = default_engine())
{
  if ( !available(eng) || !kernel::has(kernel::feature::uring_mkdirat) ) return -error::bad_syscall;
  return __oneshot(eng, [&](uring::sqe *s) { uring::prep_mkdirat(s, posix::at_fdcwd, p.c_str(), mode); });
}

inline micron::option<posix::statx_t, io::error_t>
stat(const io::path_t &p, engine &eng = default_engine())
{
  using Ret = micron::option<posix::statx_t, io::error_t>;
  if ( !available(eng) ) return Ret{ io::error_t(-error::bad_syscall) };
  posix::statx_t sx{};
  max_t r = __oneshot(eng, [&](uring::sqe *s) { uring::prep_statx(s, posix::at_fdcwd, p.c_str(), 0, posix::statx_basic_stats, &sx); });
  if ( r < 0 ) return Ret{ io::error_t(static_cast<i32>(r)) };
  return Ret{ sx };
}

inline posix::off64_t
file_size(const io::path_t &p, engine &eng = default_engine())
{
  auto r = stat(p, eng);
  if ( r.is_second() ) return -r.template cast<io::error_t>().code;
  return static_cast<posix::off64_t>(r.template cast<posix::statx_t>().stx_size);
}

inline bool
exists(const io::path_t &p, engine &eng = default_engine())
{
  return stat(p, eng).is_first();
}

inline u32
dio_align(const io::path_t &p, engine &eng = default_engine())
{
  if ( !kernel::has(kernel::feature::statx_dio_align) ) return 4096;
  constexpr u32 dio_mask = 0x2000u;      // STATX_DIOALIGN
  posix::statx_t sx{};
  const max_t r = __oneshot(eng, [&](uring::sqe *s) { uring::prep_statx(s, posix::at_fdcwd, p.c_str(), 0, dio_mask, &sx); });
  if ( r < 0 || !(sx.stx_mask & dio_mask) ) return 4096;
  const u32 a = sx.stx_dio_mem_align;
  return a ? a : 4096;
}

inline max_t
copy(const io::path_t &from, const io::path_t &to, engine &eng = default_engine())
{
  if ( !available(eng) ) return -error::bad_syscall;
  flash::file src = open_file(from, modes::read, {}, eng);
  if ( !src.valid() ) return src.raw_fd();
  stat_t input{}, output{};
  if ( const i32 e = posix::fstat(src.fd(), input) ) return e;
  const i32 flags = posix::o_wronly | posix::o_create | posix::o_cloexec | posix::o_largefile;
  const max_t fd = __oneshot(eng, [&](uring::sqe *s) {
    uring::prep_openat(s, posix::at_fdcwd, to.c_str(), flags, input.st_mode & 0777u);
  });
  flash::file dst(fd_t{ static_cast<i32>(fd) }, to.c_str(), eng);
  if ( !dst.valid() ) return dst.raw_fd();
  if ( const i32 e = posix::fstat(dst.fd(), output) ) return e;
  if ( posix::is_same_file(input, output) || !posix::__impl::stat_is_reg(output) ) return -error::invalid_arg;

  const i32 sfd = src.raw_fd();
  const i32 dfd = dst.raw_fd();

  micron::option<pool_buf, io::error_t> got = acquire_buf(eng);
  pool_buf slab = got.is_first() ? micron::move(got.cast<pool_buf>()) : pool_buf{};
  byte fallback[16384];
  byte *buf = slab.valid() ? slab.data : fallback;
  const usize cap = slab.valid() ? slab.cap : sizeof(fallback);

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
  if ( output.st_size > 0 && static_cast<u64>(output.st_size) > total ) {
    if ( const i32 e = posix::ftruncate(dst.fd(), static_cast<posix::off64_t>(total)) ) return e;
  }
  if ( const i32 e = dst.sync() ) return e;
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
  const usize n = paths.size();
  out.reserve(n);
  if ( n == 0 ) return out;
  if ( !available(eng) ) {
    for ( usize i = 0; i < n; i++ ) out.push_back(Opt{ io::error_t(-error::bad_syscall) });
    return out;
  }

  micron::vector<posix::statx_t> sx;
  sx.reserve(n);
  sx.set_size(n);
  micron::vector<__impl::__bslot> st;
  st.reserve(n);
  for ( usize i = 0; i < n; i++ ) st.push_back(__impl::__bslot{});

  micron::vector<T> bufs;
  bufs.reserve(n);
  for ( usize i = 0; i < n; i++ ) bufs.push_back(__impl::__empty_target<T>());

  usize base = 0;
  while ( base < n ) {
    const u32 W = __impl::__batch_window(eng, n - base);

    (void)__impl::__stage_and_run(
        eng, W, __ud::st_statx,
        [&](uring::sqe *s, u32 i) {
          uring::prep_statx(s, posix::at_fdcwd, paths[base + i].c_str(), 0, posix::statx_size, &sx[base + i]);
          return true;
        },
        [&](u32 i, u8, i32 res) {
          if ( i >= W ) return;
          if ( res < 0 )
            st[base + i].err = res;
          else
            st[base + i].want = sx[base + i].stx_size;
        });

    (void)__impl::__stage_and_run(
        eng, W, __ud::st_open,
        [&](uring::sqe *s, u32 i) {
          if ( st[base + i].err != 0 ) return false;
          uring::prep_openat(s, posix::at_fdcwd, paths[base + i].c_str(), static_cast<u32>(posix::o_rdonly | posix::o_cloexec | posix::o_largefile), 0u);
          return true;
        },
        [&](u32 i, u8, i32 res) {
          if ( i >= W ) return;
          if ( res < 0 )
            st[base + i].err = res;
          else
            st[base + i].fd = res;
        });

    for ( u32 i = 0; i < W; i++ ) {
      __impl::__bslot &s = st[base + i];
      if ( s.err == 0 && s.fd < 0 ) s.err = -error::io_error;
    }

    for ( u32 i = 0; i < W; i++ ) {
      __impl::__bslot &s = st[base + i];
      if ( s.err != 0 || s.fd < 0 || s.want == 0 ) continue;
      if ( s.want > __SIZE_MAX__ - micron::page_size ) {
        s.err = -error::file_too_big;
        continue;
      }
      T &buf = bufs[base + i];
      const usize count = static_cast<usize>(s.want);
      if constexpr ( requires(T t) { t.reserve(count); t.set_size(count); } ) {
        buf.reserve(count + 1);
        buf.set_size(count);
        if ( buf.size() < count ) s.err = -error::file_too_big;
      } else if constexpr ( micron::same_as<T, micron::buffer> ) {
        buf.resize(count);
      } else if ( count > buf.max_size() || (is_string<T> && count == buf.max_size()) ) {
        s.err = -error::file_too_big;
      }
    }

    for ( ;; ) {
      bool progressed = false;
      bool interrupted = false;
      const u32 staged = __impl::__stage_and_run(
          eng, W, __ud::st_read,
          [&](uring::sqe *s_, u32 i) {
            __impl::__bslot &s = st[base + i];
            if ( s.err != 0 || s.fd < 0 || s.want == 0 || s.done >= s.want ) return false;
            const u64 rem = s.want - s.done;
            const u32 chunk = rem > __impl::__max_chunk ? __impl::__max_chunk : static_cast<u32>(rem);
            uring::prep_read(s_, s.fd, static_cast<byte *>(static_cast<void *>(bufs[base + i].data())) + s.done, chunk, s.done);
            return true;
          },
          [&](u32 i, u8, i32 res) {
            if ( i >= W ) return;
            __impl::__bslot &s = st[base + i];
            if ( res < 0 ) {

              if ( res == -error::interrupted )
                interrupted = true;
              else
                s.err = res;
            } else if ( res == 0 ) {
              s.want = s.done;
            } else {
              s.done += static_cast<u64>(res);
              progressed = true;
            }
          });
      if ( staged == 0 || (!progressed && !interrupted) ) break;
    }

    for ( u32 i = 0; i < W; i++ ) {
      __impl::__bslot &s = st[base + i];
      if ( s.err == 0 && s.fd >= 0 && s.want != 0 && s.done < s.want ) s.err = -error::io_error;
    }

    (void)__impl::__stage_and_run(
        eng, W, __ud::st_close,
        [&](uring::sqe *s_, u32 i) {
          if ( st[base + i].fd < 0 ) return false;
          uring::prep_close(s_, st[base + i].fd);
          return true;
        },
        [](u32, u8, i32) { });
    for ( u32 i = 0; i < W; i++ ) st[base + i].fd = -1;

    base += W;
  }

  for ( usize k = 0; k < n; k++ ) {
    if ( st[k].err != 0 ) {
      out.push_back(Opt{ io::error_t(st[k].err) });
      continue;
    }
    if ( st[k].want == 0 ) {

      out.push_back(read_file<T>(paths[k], eng));
      continue;
    }
    const usize got = static_cast<usize>(st[k].done);
    if constexpr ( requires(T t) { t.set_size(got); } ) bufs[k].set_size(got);
    if constexpr ( micron::same_as<T, micron::buffer> )
      if ( got < bufs[k].size() ) micron::memset(bufs[k].data() + got, byte{ 0 }, bufs[k].size() - got);
    out.push_back(Opt{ micron::move(bufs[k]) });
  }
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
  const usize n = specs.size();
  out.reserve(n);
  if ( n == 0 ) return out;
  if ( !available(eng) ) {
    for ( usize i = 0; i < n; i++ ) out.push_back(Opt{ io::error_t(-error::bad_syscall) });
    return out;
  }

  micron::vector<__impl::__bslot> st;
  st.reserve(n);
  for ( usize i = 0; i < n; i++ ) {
    __impl::__bslot b{};
    b.want = specs[i].len;
    st.push_back(b);
  }

  usize base = 0;
  while ( base < n ) {
    const u32 W = __impl::__batch_window(eng, n - base);

    (void)__impl::__stage_and_run(
        eng, W, __ud::st_open,
        [&](uring::sqe *s, u32 i) {
          uring::prep_openat(s, posix::at_fdcwd, specs[base + i].path.c_str(),
                             static_cast<u32>(posix::o_wronly | posix::o_create | posix::o_trunc | posix::o_cloexec | posix::o_largefile), posix::mode_file);
          return true;
        },
        [&](u32 i, u8, i32 res) {
          if ( i >= W ) return;
          if ( res < 0 )
            st[base + i].err = res;
          else
            st[base + i].fd = res;
        });

    for ( u32 i = 0; i < W; i++ ) {
      __impl::__bslot &s = st[base + i];
      if ( s.err == 0 && s.fd < 0 ) s.err = -error::io_error;
    }

    for ( ;; ) {
      bool progressed = false;
      bool interrupted = false;
      const u32 staged = __impl::__stage_and_run(
          eng, W, __ud::st_write,
          [&](uring::sqe *s_, u32 i) {
            __impl::__bslot &s = st[base + i];
            if ( s.err != 0 || s.fd < 0 || s.done >= s.want ) return false;
            const u64 rem = s.want - s.done;
            const u32 chunk = rem > __impl::__max_chunk ? __impl::__max_chunk : static_cast<u32>(rem);
            uring::prep_write(s_, s.fd, specs[base + i].data + s.done, chunk, s.done);
            return true;
          },
          [&](u32 i, u8, i32 res) {
            if ( i >= W ) return;
            __impl::__bslot &s = st[base + i];
            if ( res < 0 ) {
              if ( res == -error::interrupted )
                interrupted = true;
              else
                s.err = res;
            } else if ( res == 0 ) {
              s.err = -error::io_error;
            } else {
              s.done += static_cast<u64>(res);
              progressed = true;
            }
          });
      if ( staged == 0 || (!progressed && !interrupted) ) break;
    }

    for ( u32 i = 0; i < W; i++ ) {
      __impl::__bslot &s = st[base + i];
      if ( s.err == 0 && s.fd >= 0 && s.done < s.want ) s.err = -error::io_error;
    }

    (void)__impl::__stage_and_run(
        eng, W, __ud::st_close,
        [&](uring::sqe *s_, u32 i) {
          if ( st[base + i].fd < 0 ) return false;
          uring::prep_close(s_, st[base + i].fd);
          return true;
        },
        [](u32, u8, i32) { });
    for ( u32 i = 0; i < W; i++ ) st[base + i].fd = -1;

    base += W;
  }

  for ( usize k = 0; k < n; k++ ) {
    if ( st[k].err != 0 )
      out.push_back(Opt{ io::error_t(st[k].err) });
    else
      out.push_back(Opt{ static_cast<max_t>(st[k].done) });
  }
  return out;
}

inline micron::vector<micron::option<posix::statx_t, io::error_t>>
stat_many(const micron::vector<io::path_t> &paths, engine &eng = default_engine())
{
  using Opt = micron::option<posix::statx_t, io::error_t>;
  micron::vector<Opt> out;
  const usize n = paths.size();
  out.reserve(n);
  if ( !available(eng) ) {
    for ( usize i = 0; i < n; i++ ) out.push_back(Opt{ io::error_t(-error::bad_syscall) });
    return out;
  }
  micron::vector<posix::statx_t> sx;
  sx.reserve(n);
  sx.set_size(n);

  micron::vector<i32> res;
  res.reserve(n);
  for ( usize i = 0; i < n; i++ ) res.push_back(-error::io_error);

  usize base = 0;
  while ( base < n ) {
    const u32 W = __impl::__batch_window(eng, n - base);
    (void)__impl::__stage_and_run(
        eng, W, __ud::st_statx,
        [&](uring::sqe *s, u32 i) {
          uring::prep_statx(s, posix::at_fdcwd, paths[base + i].c_str(), 0, posix::statx_basic_stats, &sx[base + i]);
          return true;
        },
        [&](u32 i, u8, i32 r) {
          if ( i < W ) res[base + i] = r;
        });
    base += W;
  }
  for ( usize k = 0; k < n; k++ ) {
    if ( res[k] < 0 )
      out.push_back(Opt{ io::error_t(res[k]) });
    else
      out.push_back(Opt{ sx[k] });
  }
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
