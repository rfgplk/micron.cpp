//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
//
// build: duck build benches/io_flash_bench.cpp --no-lto --no-ssp
// run  : ./bin/io_flash_bench/io_flash_bench [--csv] [--cold] [--only=<group>] [--reps=N]

#include "../src/io/console.hpp"
#include "../src/bsd/sys/time.hpp"
#include "../src/std.hpp"

#include "../src/io/flash.hpp"
#include "../src/io/fsys.hpp"
#include "../src/bsd/sys/fcntl.hpp"
#include "../src/memory_block.hpp"
#include "../src/string/strings.hpp"
#include "../src/vector/vector.hpp"

namespace mio = micron::io;
namespace mf = micron::io::flash;
namespace px = micron::posix;
namespace mc = micron;

namespace
{

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// preamble (idiom shared with benches/io_file_bench.cpp)

constexpr u32 K_MEASUREMENTS = 5;
constexpr u64 WARMUP_REPS = 2;

bool g_csv = false;
bool g_cold = false;
bool g_tmpfs = false;
u32 g_reps = K_MEASUREMENTS;
volatile u64 g_sink = 0;

// group selector bits
constexpr u32 G_LATENCY = 1u << 0;
constexpr u32 G_OPEN = 1u << 1;
constexpr u32 G_PORCELAIN = 1u << 2;
constexpr u32 G_BATCH = 1u << 3;
constexpr u32 G_QUEUE = 1u << 4;
constexpr u32 G_SEQ = 1u << 5;
u32 g_only = 0xffffffffu;

constexpr const char *DIR_DISK = "/var/tmp/mc_io_flash_bench";
constexpr const char *DIR_TMPFS = "/tmp/mc_io_flash_bench";
const char *g_dir = DIR_DISK;

[[gnu::always_inline]] inline u64
now_ns() noexcept
{
  micron::timespec_t ts{};
  micron::clock_gettime(micron::clock_monotonic, ts);
  return static_cast<u64>(ts.tv_sec) * 1000000000ULL + static_cast<u64>(ts.tv_nsec);
}

f64
median_f64(f64 *xs, u32 n) noexcept
{
  for ( u32 i = 1; i < n; ++i ) {
    const f64 key = xs[i];
    u32 j = i;
    while ( j > 0 && xs[j - 1] > key ) {
      xs[j] = xs[j - 1];
      --j;
    }
    xs[j] = key;
  }
  return xs[n / 2];
}

[[gnu::always_inline]] inline u64
splitmix64(u64 &s) noexcept
{
  u64 z = (s += 0x9e3779b97f4a7c15ULL);
  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
  return z ^ (z >> 31);
}

struct fmt2 {
  u64 whole;
  u32 frac;
};

[[gnu::always_inline]] inline fmt2
to_fmt2(f64 v) noexcept
{
  if ( v < 0 ) v = 0;
  const u64 s = static_cast<u64>(v * 100.0 + 0.5);
  return { s / 100, static_cast<u32>(s % 100) };
}

struct line {
  char buf[256];
  u32 pos;

  constexpr line() noexcept : pos(0) { }

  void
  s(const char *p) noexcept
  {
    while ( *p ) buf[pos++] = *p++;
  }

  void
  col(u32 c) noexcept
  {
    while ( pos < c ) buf[pos++] = ' ';
  }

  void
  u_at(u64 v, u32 end_col) noexcept
  {
    char t[24];
    u32 n = 0;
    if ( v == 0 )
      t[n++] = '0';
    else
      while ( v ) {
        t[n++] = static_cast<char>('0' + (v % 10));
        v /= 10;
      }
    while ( pos + n < end_col ) buf[pos++] = ' ';
    while ( n ) buf[pos++] = t[--n];
  }

  void
  f2_at(fmt2 f, u32 end_col) noexcept
  {
    char t[24];
    u32 n = 0;
    u64 w = f.whole;
    if ( w == 0 )
      t[n++] = '0';
    else
      while ( w ) {
        t[n++] = static_cast<char>('0' + (w % 10));
        w /= 10;
      }
    while ( pos + n + 3 < end_col ) buf[pos++] = ' ';
    while ( n ) buf[pos++] = t[--n];
    buf[pos++] = '.';
    buf[pos++] = static_cast<char>('0' + (f.frac / 10));
    buf[pos++] = static_cast<char>('0' + (f.frac % 10));
  }

  void
  emit() noexcept
  {
    buf[pos++] = '\n';
    micron::posix::write(1, buf, pos);
  }
};

inline void
emit_str(const char *p) noexcept
{
  usize n = 0;
  while ( p[n] ) ++n;
  micron::posix::write(1, p, n);
}

struct rec {
  u64 n = 0;            // logical ops (files, blocks) per measured iteration
  usize bytes = 0;      // payload bytes per measured iteration
  f64 ns = 0;           // median ns per measured iteration
};

// a timed pass should take roughly this long regardless of whether the op costs 300 ns or 3 ms.
// without this the device-bound cases (fsync ~360 us, whole-file write ~3 ms) dominate the suite.
constexpr u64 TARGET_PASS_NS = 20000000ULL;      // 20 ms

// calibrate an iteration count from one untimed sample; `hint` is the ceiling.
template<typename Fn>
u64
calibrate(Fn &&fn, u64 hint) noexcept
{
  const u64 t0 = now_ns();
  g_sink += static_cast<u64>(fn());
  const u64 dt = now_ns() - t0;
  if ( dt == 0 ) return hint;
  u64 n = TARGET_PASS_NS / dt;
  if ( n < 1 ) n = 1;
  return n > hint ? hint : n;
}

template<typename Fn>
rec
measure_plain(Fn &&fn, u64 iters_max, u64 n, usize bytes) noexcept
{
  rec r;
  r.n = n;
  r.bytes = bytes;
  const u64 iters = calibrate(fn, iters_max);

  for ( u64 w = 0; w < WARMUP_REPS; ++w )
    for ( u64 i = 0; i < iters; ++i ) g_sink += static_cast<u64>(fn());

  f64 ns_s[16];
  const u32 k = g_reps > 16 ? 16 : g_reps;
  for ( u32 m = 0; m < k; ++m ) {
    const u64 t0 = now_ns();
    for ( u64 i = 0; i < iters; ++i ) g_sink += static_cast<u64>(fn());
    const u64 t1 = now_ns();
    ns_s[m] = static_cast<f64>(t1 - t0) / static_cast<f64>(iters);
  }
  r.ns = median_f64(ns_s, k);
  return r;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// reporting

void
report(const char *layer, const char *cs, const rec &r, f64 base_ns) noexcept
{
  const f64 gibs = (r.ns > 0) ? (static_cast<f64>(r.bytes) / r.ns) / 1.073741824 : 0.0;
  const f64 ratio = (r.ns > 0 && base_ns > 0) ? r.ns / base_ns : 0.0;
  if ( g_csv ) {
    mio::println(layer, ",", cs, ",", r.n, ",", (u64)r.bytes, ",", to_fmt2(r.ns).whole, ".", to_fmt2(r.ns).frac, ",", to_fmt2(gibs).whole,
                 ".", to_fmt2(gibs).frac, ",", to_fmt2(ratio).whole, ".", to_fmt2(ratio).frac);
    return;
  }
  line l;
  l.s(layer);
  l.col(20);
  l.s(cs);
  l.u_at(r.n, 44);
  l.u_at(static_cast<u64>(r.bytes), 57);
  l.f2_at(to_fmt2(r.ns), 70);
  l.f2_at(to_fmt2(gibs), 80);
  l.f2_at(to_fmt2(ratio), 89);
  l.emit();
}

void
note(const char *s) noexcept
{
  if ( g_csv ) return;
  emit_str(s);
}

void
hdr(const char *s) noexcept
{
  if ( g_csv ) return;
  emit_str("\n");
  emit_str(s);
  emit_str("\n");
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// fixture. every path_t is built HERE -- io::path_t is sstr<4096>, so constructing one inside a
// measured lambda would measure a 4 KiB memset.

constexpr usize LAT_SZ = 4u << 20;
constexpr usize SEQ_SZ = 16u << 20;
constexpr u32 BATCH_MAX = 512;
constexpr usize BATCH_SMALL = 4096;
constexpr usize BATCH_LARGE = 65536;
constexpr usize QUEUE_BUF = 8u << 20;

struct fixture {
  mio::path_t lat;
  mio::path_t seq_r, seq_w;
  mio::path_t churn;
  mio::path_t whole_r[3], whole_w[3];
  mc::vector<mio::path_t> small;      // BATCH_MAX x 4 KiB
  mc::vector<mio::path_t> large;      // 128 x 64 KiB
  i32 lat_fd = -1, seq_fd = -1, seqw_fd = -1;
  bool ok = false;
};

const usize WHOLE_SZ[3] = { 1024, 65536, 1048576 };

mio::path_t
mk_path(const char *stem, i32 idx) noexcept
{
  char buf[256];
  usize i = 0;
  for ( const char *p = g_dir; *p; ++p ) buf[i++] = *p;
  buf[i++] = '/';
  for ( const char *p = stem; *p; ++p ) buf[i++] = *p;
  if ( idx >= 0 ) {
    char num[16];
    i32 j = 15;
    num[j--] = '\0';
    if ( idx == 0 ) num[j--] = '0';
    for ( i32 x = idx; x > 0; x /= 10 ) num[j--] = static_cast<char>('0' + (x % 10));
    for ( const char *p = &num[j + 1]; *p; ++p ) buf[i++] = *p;
  }
  buf[i++] = '.';
  buf[i++] = 'b';
  buf[i++] = 'i';
  buf[i++] = 'n';
  buf[i] = '\0';
  return mio::path_t(buf);
}

// write `bytes` of pseudo-random content via raw posix (never through flash -- fixture setup must
bool
stage(const mio::path_t &p, usize bytes) noexcept
{
  i32 fd = static_cast<i32>(px::openat(px::at_fdcwd, p.c_str(), px::o_wronly | px::o_create | px::o_trunc, px::mode_file));
  if ( fd < 0 ) return false;
  micron::buffer b(bytes ? bytes : 1);
  u64 rng = 0x5eed ^ static_cast<u64>(bytes);
  byte *d = b.data();
  for ( usize i = 0; i + 8 <= bytes; i += 8 ) {
    const u64 v = splitmix64(rng);
    for ( usize k = 0; k < 8; ++k ) d[i + k] = static_cast<byte>((v >> (k * 8)) & 0xff);
  }
  usize done = 0;
  while ( done < bytes ) {
    const max_t w = px::pwrite(fd, d + done, bytes - done, static_cast<px::off64_t>(done));
    if ( w <= 0 ) break;
    done += static_cast<usize>(w);
  }
  px::close(fd);
  return done == bytes;
}

// best-effort page-cache eviction for --cold. fadv_dontneed drops only clean, unreferenced pages --
// the ~3 syscalls it costs are inside the timed region; against a cold NVMe read (~100 us) that is
// ~2%, and it is charged identically to every layer under comparison.
[[gnu::always_inline]] inline void
evict(const mio::path_t &p) noexcept
{
  if ( !g_cold ) return;
  const i32 fd = static_cast<i32>(px::openat(px::at_fdcwd, p.c_str(), px::o_rdonly, 0u));
  if ( fd < 0 ) return;
  px::fadvise(fd, 0, 0, px::fadv_dontneed);
  px::close(fd);
}

bool
setup(fixture &fx) noexcept
{
  px::mkdir(g_dir, 0755u);

  fx.lat = mk_path("lat", -1);
  fx.seq_r = mk_path("seqr", -1);
  fx.seq_w = mk_path("seqw", -1);
  fx.churn = mk_path("churn", -1);
  for ( i32 i = 0; i < 3; ++i ) {
    fx.whole_r[i] = mk_path("wr", i);
    fx.whole_w[i] = mk_path("ww", i);
  }

  if ( !stage(fx.lat, LAT_SZ) ) return false;
  if ( !stage(fx.seq_r, SEQ_SZ) ) return false;
  if ( !stage(fx.seq_w, SEQ_SZ) ) return false;
  if ( !stage(fx.churn, 4096) ) return false;
  for ( i32 i = 0; i < 3; ++i )
    if ( !stage(fx.whole_r[i], WHOLE_SZ[i]) ) return false;

  fx.small.reserve(BATCH_MAX);
  for ( u32 i = 0; i < BATCH_MAX; ++i ) {
    mio::path_t p = mk_path("s", static_cast<i32>(i));
    if ( !stage(p, BATCH_SMALL) ) return false;
    fx.small.push_back(p);
  }
  fx.large.reserve(128);
  for ( u32 i = 0; i < 128; ++i ) {
    mio::path_t p = mk_path("l", static_cast<i32>(i));
    if ( !stage(p, BATCH_LARGE) ) return false;
    fx.large.push_back(p);
  }

  fx.lat_fd = static_cast<i32>(px::openat(px::at_fdcwd, fx.lat.c_str(), px::o_rdwr, 0u));
  fx.seq_fd = static_cast<i32>(px::openat(px::at_fdcwd, fx.seq_r.c_str(), px::o_rdonly, 0u));
  fx.seqw_fd = static_cast<i32>(px::openat(px::at_fdcwd, fx.seq_w.c_str(), px::o_rdwr, 0u));
  if ( fx.lat_fd < 0 || fx.seq_fd < 0 || fx.seqw_fd < 0 ) return false;

  fx.ok = true;
  return true;
}

void
cleanup(fixture &fx) noexcept
{
  if ( fx.lat_fd >= 0 ) px::close(fx.lat_fd);
  if ( fx.seq_fd >= 0 ) px::close(fx.seq_fd);
  if ( fx.seqw_fd >= 0 ) px::close(fx.seqw_fd);
  px::unlink(fx.lat.c_str());
  px::unlink(fx.seq_r.c_str());
  px::unlink(fx.seq_w.c_str());
  px::unlink(fx.churn.c_str());
  for ( i32 i = 0; i < 3; ++i ) {
    px::unlink(fx.whole_r[i].c_str());
    px::unlink(fx.whole_w[i].c_str());
  }
  for ( usize i = 0; i < fx.small.size(); ++i ) px::unlink(fx.small[i].c_str());
  for ( usize i = 0; i < fx.large.size(); ++i ) px::unlink(fx.large[i].c_str());
  px::rmdir(g_dir);
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// group A -- per-op latency floor

void
bench_latency(fixture &fx, mf::engine &eng) noexcept
{
  hdr("-- A. per-op latency floor --");
  constexpr u64 IT = 4000;
  const i32 fd = fx.lat_fd;

  const rec pf = measure_plain([&]() -> u64 { return static_cast<u64>(px::fadvise(fd, 0, 0, px::fadv_normal) + 1); }, IT, 1, 0);
  report("posix/oneshot", "fadvise(normal)", pf, 0.0);
  const rec ff = measure_plain([&]() -> u64 { return static_cast<u64>(mf::fadvise(fd, 0, 0, px::fadv_normal) + 1); }, IT, 1, 0);
  report("flash/oneshot", "fadvise(normal)", ff, pf.ns);

  const rec ps = measure_plain([&]() -> u64 { return static_cast<u64>(px::fsync(fd) + 1); }, IT, 1, 0);
  report("posix/oneshot", "fsync", ps, 0.0);
  const rec fs = measure_plain([&]() -> u64 { return static_cast<u64>(mf::fsync(fd) + 1); }, IT, 1, 0);
  report("flash/oneshot", "fsync", fs, ps.ns);

  {
    px::stat_t sx{};
    const rec pt = measure_plain(
        [&]() -> u64 { return static_cast<u64>(px::stat(fx.lat.c_str(), sx) + 1); }, IT, 1, 0);
    report("posix/oneshot", "stat(path)", pt, 0.0);
    const rec ft = measure_plain([&]() -> u64 { return static_cast<u64>(mf::fstat(fd, sx, eng) + 1); }, IT, 1, 0);
    report("flash/oneshot", "fstat(fd)", ft, pt.ns);
  }

  {
    byte b[8];
    const rec pr = measure_plain([&]() -> u64 { return static_cast<u64>(px::pread(fd, b, 4, 0) + 1); }, IT, 1, 4);
    report("posix/rw", "pread 4B", pr, 0.0);
    const rec fr = measure_plain([&]() -> u64 { return static_cast<u64>(mf::pread(fd, b, 4, 0) + 1); }, IT, 1, 4);
    report("flash/rw", "pread 4B", fr, pr.ns);
    // same call with the engine hoisted: isolates the [[gnu::noinline]] default_engine() TLS resolve
    const rec fh = measure_plain([&]() -> u64 { return static_cast<u64>(mf::pread(fd, b, 4, 0, eng) + 1); }, IT, 1, 4);
    report("flash/rw", "pread 4B (eng hoisted)", fh, pr.ns);
  }
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// group G -- open/close churn + the sstr control

void
bench_open(fixture &fx, mf::engine &eng) noexcept
{
  hdr("-- G. open/close churn (both layers embed sstr<4096>; ctrl rows isolate it) --");
  constexpr u64 IT = 2000;

  const rec pr = measure_plain(
      [&]() -> u64 {
        i32 fd = static_cast<i32>(px::openat(px::at_fdcwd, fx.churn.c_str(), px::o_rdonly, 0u));
        if ( fd >= 0 ) px::close(fd);
        return static_cast<u64>(fd + 1);
      },
      IT, 1, 0);
  report("posix/open", "raw openat+close", pr, 0.0);

  const rec pf = measure_plain(
      [&]() -> u64 {
        mio::file f(fx.churn.c_str(), mio::modes::read);
        return static_cast<u64>(f.raw_fd() + 1);
      },
      IT, 1, 0);
  report("posix/open", "io::file", pf, pr.ns);

  const rec fo = measure_plain(
      [&]() -> u64 {
        mf::file f = mf::open_file(fx.churn, mio::modes::read);
        return static_cast<u64>(f.raw_fd() + 1);
      },
      IT, 1, 0);
  report("flash/open", "open_file+close", fo, pr.ns);

  // controls: what fraction of the above is pure memset?
  {
    const char *cs = fx.churn.c_str();
    const rec c1 = measure_plain(
        [&]() -> u64 {
          mc::sstr<4096> s(cs);
          return static_cast<u64>(s.size());
        },
        IT, 1, 0);
    report("ctrl/sstr", "sstr<4096>(cstr)", c1, 0.0);
    const rec c2 = measure_plain(
        [&]() -> u64 {
          mc::sstr<128> s(cs);
          return static_cast<u64>(s.size());
        },
        IT, 1, 0);
    report("ctrl/sstr", "sstr<128>(cstr)", c2, 0.0);
  }
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// group C -- whole-file porcelain

void
bench_porcelain(fixture &fx, mf::engine &eng) noexcept
{
  hdr("-- C. whole-file porcelain --");
  const u64 its[3] = { 1500, 600, 120 };

  for ( i32 i = 0; i < 3; ++i ) {
    const usize sz = WHOLE_SZ[i];
    const u64 it = its[i];

    const rec pr = measure_plain(
        [&]() -> u64 {
          evict(fx.whole_r[i]);
          auto r = mio::read_file<mc::string>(fx.whole_r[i]);
          return r.is_first() ? static_cast<u64>(r.template cast<mc::string>().size()) : 1u;
        },
        it, 1, sz);
    report("posix/whole", "read_file", pr, 0.0);

    const rec fr = measure_plain(
        [&]() -> u64 {
          evict(fx.whole_r[i]);
          auto r = mf::read_file<mc::string>(fx.whole_r[i]);
          return r.is_first() ? static_cast<u64>(r.template cast<mc::string>().size()) : 1u;
        },
        it, 1, sz);
    report("flash/whole", "read_file", fr, pr.ns);

    {
      mc::string target;
      const rec ft = measure_plain([&]() -> u64 { return static_cast<u64>(mf::read_file(fx.whole_r[i], target) + 1); }, it, 1, sz);
      report("flash/whole", "read_file(p,target)", ft, pr.ns);
    }

    {
      mc::string payload(sz, 'z');
      const rec pw = measure_plain([&]() -> u64 { return static_cast<u64>(mio::write_file(fx.whole_w[i], payload) + 1); }, it, 1, sz);
      report("posix/whole", "write_file", pw, 0.0);
      const rec fw = measure_plain([&]() -> u64 { return static_cast<u64>(mf::write_file(fx.whole_w[i], payload) + 1); }, it, 1, sz);
      report("flash/whole", "write_file", fw, pw.ns);
      const rec fws
          = measure_plain([&]() -> u64 { return static_cast<u64>(mf::write_file_sync(fx.whole_w[i], payload) + 1); }, it, 1, sz);
      report("flash/whole", "write_file_sync", fws, pw.ns);
    }
  }

}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// group D -- batch. the money shot.

void
bench_batch(fixture &fx, mf::engine &eng) noexcept
{
  hdr("-- D. batch: read_files(N) vs a serial loop --");
  const u32 Ns[4] = { 8, 32, 128, 512 };
  const u64 its[4] = { 120, 40, 12, 4 };

  for ( u32 t = 0; t < 4; ++t ) {
    const u32 N = Ns[t];
    const u64 it = its[t];
    const usize payload = static_cast<usize>(N) * BATCH_SMALL;

    mc::vector<mio::path_t> slice;
    slice.reserve(N);
    for ( u32 i = 0; i < N; ++i ) slice.push_back(fx.small[i]);

    const rec ps = measure_plain(
        [&]() -> u64 {
          u64 acc = 0;
          for ( u32 i = 0; i < N; ++i ) {
            evict(slice[i]);
            auto r = mio::read_file<mc::string>(slice[i]);
            if ( r.is_first() ) acc += r.template cast<mc::string>().size();
          }
          return acc;
        },
        it, N, payload);
    report("posix/batch", "serial read_file xN", ps, 0.0);

    const rec fserial = measure_plain(
        [&]() -> u64 {
          u64 acc = 0;
          for ( u32 i = 0; i < N; ++i ) {
            evict(slice[i]);
            auto r = mf::read_file<mc::string>(slice[i]);
            if ( r.is_first() ) acc += r.template cast<mc::string>().size();
          }
          return acc;
        },
        it, N, payload);
    report("flash/batch", "serial read_file xN", fserial, ps.ns);

    const rec fbatch = measure_plain(
        [&]() -> u64 {
          for ( u32 i = 0; i < N; ++i ) evict(slice[i]);
          auto v = mf::read_files<mc::string>(slice, eng);
          u64 acc = 0;
          for ( usize i = 0; i < v.size(); ++i )
            if ( v[i].is_first() ) acc += v[i].template cast<mc::string>().size();
          return acc;
        },
        it, N, payload);
    report("flash/batch", "read_files(N)", fbatch, ps.ns);

    const rec pstat = measure_plain(
        [&]() -> u64 {
          u64 acc = 0;
          px::stat_t sx{};
          for ( u32 i = 0; i < N; ++i )
            acc += static_cast<u64>(px::stat(slice[i].c_str(), sx) + 1);
          return acc;
        },
        it, N, 0);
    report("posix/batch", "serial stat xN", pstat, 0.0);

    const rec fstat_s = measure_plain(
        [&]() -> u64 {
          u64 acc = 0;
          for ( u32 i = 0; i < N; ++i ) {
            auto r = mf::stat(slice[i]);
            acc += r.is_first() ? 1u : 0u;
          }
          return acc;
        },
        it, N, 0);
    report("flash/batch", "serial stat xN", fstat_s, pstat.ns);

    const rec fstat_b = measure_plain(
        [&]() -> u64 {
          auto v = mf::stat_many(slice, eng);
          u64 acc = 0;
          for ( usize i = 0; i < v.size(); ++i ) acc += v[i].is_first() ? 1u : 0u;
          return acc;
        },
        it, N, 0);
    report("flash/batch", "stat_many(N)", fstat_b, pstat.ns);

    if ( !g_csv && t + 1 < 4 ) emit_str("\n");
  }
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// group E -- queued POSIX AIO

void
bench_queue(fixture &fx, mf::engine &eng) noexcept
{
  hdr("-- E. queue-layer ceiling (hand-rolled queue_read -> submit_wait -> drain) --");
  const u32 QDs[5] = { 1, 4, 16, 64, 128 };
  const usize blocks[2] = { 4096, 65536 };
  const i32 fd = fx.seq_fd;
  micron::buffer io(QUEUE_BUF);

  for ( u32 b = 0; b < 2; ++b ) {
    const usize blk = blocks[b];
    for ( u32 q = 0; q < 5; ++q ) {
      const u32 QD = QDs[q];
      if ( static_cast<usize>(QD) * blk > QUEUE_BUF ) continue;
      const u64 it = blk <= 4096 ? (QD >= 64 ? 400u : 1200u) : (QD >= 64 ? 60u : 300u);

      const rec r = measure_plain(
          [&]() -> u64 {
            byte *base = io.data();
            for ( u32 i = 0; i < QD; ++i )
              (void)mf::queue_read(eng, fd, base + static_cast<usize>(i) * blk, static_cast<u32>(blk), static_cast<u64>(i) * blk,
                                   static_cast<u64>(i));
            (void)mf::submit_wait(eng, QD);
            u64 acc = 0;
            (void)mf::drain(eng, QD, [&](u64, i32 res) { acc += static_cast<u64>(res); });
            return acc;
          },
          it, QD, static_cast<usize>(QD) * blk);
      // report per-op, not per-iteration, so the QD rows are comparable
      rec per = r;
      per.ns = r.ns / static_cast<f64>(QD);
      per.bytes = blk;
      char nm[40];
      usize k = 0;
      const char *pfx = blk == 4096 ? "QD=" : "QD=";
      for ( const char *p = pfx; *p; ++p ) nm[k++] = *p;
      if ( QD >= 100 ) nm[k++] = static_cast<char>('0' + (QD / 100) % 10);
      if ( QD >= 10 ) nm[k++] = static_cast<char>('0' + (QD / 10) % 10);
      nm[k++] = static_cast<char>('0' + QD % 10);
      for ( const char *p = blk == 4096 ? " x 4K" : " x 64K"; *p; ++p ) nm[k++] = *p;
      nm[k] = '\0';
      report("flash/queue", nm, per, 0.0);
    }
    if ( !g_csv && b == 0 ) emit_str("\n");
  }
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// group B -- sequential throughput sweep

void
bench_seq(fixture &fx, mf::engine &eng) noexcept
{
  hdr("-- B. sequential sweep --");
  const usize sizes[6] = { 4096, 16384, 65536, 262144, 1048576, 4194304 };
  const i32 rfd = fx.seq_fd;
  const i32 wfd = fx.seqw_fd;
  micron::buffer b(4u << 20);
  micron::buffer src(4u << 20);
  src.data()[0] = static_cast<byte>(0x5a);

  for ( u32 i = 0; i < 6; ++i ) {
    const usize sz = sizes[i];
    const u64 it = sz <= 65536 ? 1500u : (sz <= 262144 ? 600u : (sz <= 1048576 ? 300u : 80u));
    const u64 nblk = SEQ_SZ / sz;
    u64 turn = 0;

    const rec mc_ = measure_plain(
        [&]() -> u64 {
          micron::memcpy(b.data(), src.data(), sz);
          return static_cast<u64>(b.data()[0]);
        },
        it, 1, sz);
    report("ctrl/mem", "memcpy", mc_, 0.0);

    turn = 0;
    const rec pr = measure_plain(
        [&]() -> u64 {
          const u64 off = (turn++ % nblk) * sz;
          return static_cast<u64>(px::pread(rfd, b.data(), sz, static_cast<px::off64_t>(off)) + 1);
        },
        it, 1, sz);
    report("posix/rw", "pread", pr, mc_.ns);

    turn = 0;
    const rec fr = measure_plain(
        [&]() -> u64 {
          const u64 off = (turn++ % nblk) * sz;
          return static_cast<u64>(mf::pread(rfd, b.data(), sz, off) + 1);
        },
        it, 1, sz);
    report("flash/rw", "pread", fr, pr.ns);

    turn = 0;
    const rec pw = measure_plain(
        [&]() -> u64 {
          const u64 off = (turn++ % nblk) * sz;
          return static_cast<u64>(px::pwrite(wfd, src.data(), sz, static_cast<px::off64_t>(off)) + 1);
        },
        it, 1, sz);
    report("posix/rw", "pwrite", pw, mc_.ns);

    turn = 0;
    const rec fw = measure_plain(
        [&]() -> u64 {
          const u64 off = (turn++ % nblk) * sz;
          return static_cast<u64>(mf::pwrite(wfd, src.data(), sz, off) + 1);
        },
        it, 1, sz);
    report("flash/rw", "pwrite", fw, pw.ns);

    if ( !g_csv && i + 1 < 6 ) emit_str("\n");
  }
}


void
banner(mf::engine &eng) noexcept
{
  const char *tier = "none";
  switch ( eng.level() ) {
  case mf::tier::none:
    tier = "none";
    break;
  case mf::tier::basic:
    tier = "basic";
    break;
  }
  if ( g_csv ) {
    mio::println("# k=", (u64)g_reps, " warmup=", (u64)WARMUP_REPS, " dir=", g_dir, " cold=", g_cold ? 1 : 0);
    mio::println("layer,case,n,bytes,ns_per_op,gib_s,x_base");
    return;
  }
  emit_str("=== MICRON io::flash -- latency/throughput (median-of-k, wall-ns) ===\n");
  line l;
  l.s("tier=");
  l.s(tier);
  l.s("  dir=");
  l.s(g_dir);
  l.emit();
  emit_str("layer               case                                 n        bytes    ns/op   GiB/s   x-base\n");
  emit_str("-----------------------------------------------------------------------------------------------------------\n");
}

bool
prefix_eq(const char *s, const char *p) noexcept
{
  while ( *p )
    if ( *s++ != *p++ ) return false;
  return true;
}

bool
str_eq(const char *a, const char *b) noexcept
{
  while ( *a && *b )
    if ( *a++ != *b++ ) return false;
  return *a == *b;
}

u32
parse_only(const char *v) noexcept
{
  if ( str_eq(v, "latency") ) return G_LATENCY;
  if ( str_eq(v, "open") ) return G_OPEN;
  if ( str_eq(v, "porcelain") ) return G_PORCELAIN;
  if ( str_eq(v, "batch") ) return G_BATCH;
  if ( str_eq(v, "queue") ) return G_QUEUE;
  if ( str_eq(v, "seq") ) return G_SEQ;
  return 0xffffffffu;
}

}      // namespace

int
main(int argc, char **argv)
{
  for ( int i = 1; i < argc; ++i ) {
    const char *a = argv[i];
    if ( str_eq(a, "--csv") )
      g_csv = true;
    else if ( str_eq(a, "--cold") )
      g_cold = true;
    else if ( str_eq(a, "--tmpfs") )
      g_tmpfs = true;
    else if ( prefix_eq(a, "--only=") )
      g_only = parse_only(a + 7);
    else if ( prefix_eq(a, "--reps=") ) {
      u32 v = 0;
      for ( const char *p = a + 7; *p >= '0' && *p <= '9'; ++p ) v = v * 10 + static_cast<u32>(*p - '0');
      if ( v > 0 ) g_reps = v;
    }
  }
  if ( g_tmpfs ) g_dir = DIR_TMPFS;

  mf::engine &eng = mf::default_engine();
  if ( !eng.live() || eng.level() < mf::tier::basic ) {
    emit_str("io_flash_bench: SKIP (AIO engine unavailable)\n");
    return 0;
  }

  banner(eng);

  fixture fx;
  if ( !setup(fx) ) {
    emit_str("io_flash_bench: fixture setup FAILED (disk full?)\n");
    cleanup(fx);
    return 1;
  }

  try {
    if ( g_only & G_LATENCY ) bench_latency(fx, eng);
    if ( g_only & G_OPEN ) bench_open(fx, eng);
    if ( g_only & G_PORCELAIN ) bench_porcelain(fx, eng);
    if ( g_only & G_BATCH ) bench_batch(fx, eng);
    if ( g_only & G_QUEUE ) bench_queue(fx, eng);
    if ( g_only & G_SEQ ) bench_seq(fx, eng);
  } catch ( ... ) {
    emit_str("  (aborted: an io op threw)\n");
  }

  cleanup(fx);
  mio::fflush(mio::stdout);
  if ( g_sink == 0xffffffffffffffffULL ) mio::println("");
  return 0;
}
