//  copyright since 2024 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file
#pragma once

#ifdef BLAS_BENCH_MICRON
#include "../../src/chrono/clock.hpp"
#include "../../src/io/console.hpp"
#include "../../src/math/blas/blas.hpp"
#else
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#endif

namespace vs
{
#ifdef BLAS_BENCH_MICRON
using micron::posix::read;
using micron::posix::write;
#else
using f32 = float;
using f64 = double;
#endif

static long long
now()
{
#ifdef BLAS_BENCH_MICRON
  return micron::chrono::thread_cpu_ns();
#else
  timespec ts{};
  if ( clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) ) return -1;
  return ts.tv_sec * 1000000000LL + ts.tv_nsec;
#endif
}

static bool
equal(const char *a, const char *b)
{
  while ( *a && *a == *b ) ++a, ++b;
  return *a == *b;
}

static unsigned
number(const char *s)
{
  if ( !*s ) return ~0u;
  unsigned v = 0;
  for ( ; *s; ++s ) {
    if ( *s < '0' || *s > '9' || v > 100000000u ) return ~0u;
    v = v * 10 + unsigned(*s - '0');
  }
  return v;
}

static bool
dump(const void *p, unsigned bytes)
{
  auto *data = static_cast<const char *>(p);
  while ( bytes ) {
    auto n = write(1, data, bytes);
    if ( n <= 0 ) return false;
    data += n;
    bytes -= n;
  }
  return true;
}

// gate perf around the measured batch only
template<unsigned N>
static bool
control(int fd, const char (&request)[N])
{
  char ack[16]{};
  return fd < 0 || (write(fd, request, N - 1) == N - 1 && read(fd, ack, sizeof(ack)) >= 4 && equal(ack, "ack\n"));
}

constexpr unsigned capacity = 1u << 22;

struct problem {
  const char *op;
  unsigned m, n, k, samples;
  int fd;

  bool
  is(const char *s) const
  {
    return equal(op, s);
  }
};

template<typename T> struct benchmark: problem {
  alignas(64) static inline T a[capacity], b[capacity], c[capacity];
  T result{};

  int run();

  int
  prepare()
  {
    unsigned seed = 0x7d36c109u;
    auto fill = [&](T *p, unsigned size) {
      for ( unsigned i = 0; i < size; ++i ) {
        seed = seed * 1664525u + 1013904223u;
        p[i] = T(int(seed >> 22) - 512) / T(1024);
      }
    };
    unsigned len = is("dot2") ? 2 * n : n;
    fill(a, m * k > m * len ? m * k : m * len);
    fill(b, is("symm") || is("trmm") || is("trsm") ? m * n : (len * k > m ? len * k : m));
    fill(c, m * n);
    if ( is("trsm") || is("trmm") || is("trsv") ) {
      for ( unsigned i = 0; i < m; ++i ) {
        for ( unsigned j = 0; j < i; ++j ) a[i * m + j] *= T(0x1p-20);
        a[i * m + i] = T(1);
      }
    }
    return run();
  }

  template<typename F>
  int
  measure(T *out, unsigned count, F execute)
  {
    auto batch = [&] [[gnu::noinline]] (unsigned repeats) {
      auto start = now();
      for ( unsigned i = 0; i < repeats; ++i ) {
        execute();
        asm volatile("" : : "r"(out) : "memory");
      }
      auto end = now();
      if ( start < 0 || end < start ) __builtin_trap();
      return end - start;
    };
    batch(1);
    if ( !samples ) return dump(out, count * sizeof(T)) ? 0 : 1;
    unsigned repeats = 1;
    while ( batch(repeats) < 2000000 && repeats < (1u << 24) ) repeats *= 2;
    long long elapsed[1000];
    if ( !control(fd, "enable\n") ) return 3;
    for ( unsigned i = 0; i < samples; ++i ) elapsed[i] = batch(repeats);
    if ( !control(fd, "disable\n") ) return 3;
    for ( unsigned i = 0; i < samples; ++i ) {
#ifdef BLAS_BENCH_MICRON
      micron::io::println(repeats, ",", elapsed[i]);
#else
      printf("%u,%lld\n", repeats, elapsed[i]);
#endif
    }
    return 0;
  }
};
}      // namespace vs

// operation precision m n k samples and optional perf socket
int
main(int argc, char **argv)
{
  using namespace vs;
  if ( argc != 7 && argc != 8 ) return 2;
  problem p{ argv[1], number(argv[3]), number(argv[4]), number(argv[5]), number(argv[6]), -1 };
  if ( argc == 8 ) {
    p.fd = int(number(argv[7]));
    if ( p.fd < 3 || !p.samples ) return 2;
  }
  if ( !p.m || !p.n || !p.k || p.samples > 1000 || p.m > capacity / p.n || p.m > capacity / p.k || p.n > capacity / p.k ) return 2;
  if ( p.is("dot2") && (p.n > capacity / 2 || p.m != 1 || p.k != 1) ) return 2;
  if ( (p.is("symv") || p.is("trsv") || p.is("symm") || p.is("trmm") || p.is("trsm") || p.is("syrk") || p.is("syr2k")) && p.m != p.n )
    return 2;
  if ( equal(argv[2], "f64") ) return benchmark<f64>{ p }.prepare();
  if ( equal(argv[2], "f32") ) return benchmark<f32>{ p }.prepare();
#ifdef BLAS_BENCH_MICRON
  if ( equal(argv[2], "double") ) return benchmark<double>{ p }.prepare();
  if ( equal(argv[2], "float") ) return benchmark<float>{ p }.prepare();
#endif
  return 2;
}
