//  copyright since 2024 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file
#pragma once

#ifdef FFT_BENCH_MICRON
#include "../../src/chrono/clock.hpp"
#include "../../src/io/console.hpp"
#include "../../src/math/fft.hpp"
using micron::math::complex;
#else
#include <chrono>
#include <complex>
#include <cstdio>
using std::complex;
#endif

namespace vs
{
enum class operation {
  c2c,
  inverse,
  square,
  r2c,
  c2r,
  dct1,
  dct2,
  dct3,
  dct4,
  dst1,
  dst2,
  dst3,
  dst4,
  dht,
  fftw_hc,
  fftw_inv,
  fftpack_hc,
  fftpack_inv,
  dht2d
};
constexpr const char *names[] = { "c2c",  "inverse", "square", "r2c", "c2r",     "dct1",     "dct2",       "dct3",        "dct4", "dst1",
                                  "dst2", "dst3",    "dst4",   "dht", "fftw_hc", "fftw_inv", "fftpack_hc", "fftpack_inv", "dht2d" };
constexpr unsigned capacity = 1u << 18;

static auto
now()
{
#ifdef FFT_BENCH_MICRON
  return micron::chrono::mono_ns();
#else
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

static bool
dump(const void *output, unsigned bytes)
{
#ifdef FFT_BENCH_MICRON
  auto *p = static_cast<const char *>(output);
  while ( bytes ) {
    auto written = micron::posix::write(1, p, bytes);
    if ( written <= 0 ) return false;
    bytes -= unsigned(written);
    p += written;
  }
  return true;
#else
  return std::fwrite(output, 1, bytes, stdout) == bytes;
#endif
}

template<typename F> struct benchmark {
  static_assert(sizeof(complex<F>) == sizeof(F) * 2);
  alignas(64) static inline complex<F> x[capacity], y[capacity];
  alignas(64) static inline F a[capacity], b[capacity];
  operation op;
  unsigned n, samples, iterations;

  int run();

  template<typename Function>
  int
  measure(Function execute)
  {
    unsigned count = op == operation::square || op == operation::dht2d ? n * n : n;
    unsigned seed = 0x7d36c109u;
    auto sample = [&] {
      seed = seed * 1664525u + 1013904223u;
      return F(int(seed >> 16) - 32768) / F(32768);
    };
    for ( unsigned i = 0; i < count; ++i ) {
      a[i] = sample();
      x[i] = complex<F>(a[i], sample());
    }
    if ( op == operation::c2r ) {
      x[0] = complex<F>(a[0]);
      if ( !(n & 1) ) x[n / 2] = complex<F>(a[n / 2]);
    }
    bool real = op >= operation::c2r;
    const void *out = real ? static_cast<void *>(b) : static_cast<void *>(y);
    auto loop = [&](unsigned repeats) {
      auto start = now();
      for ( unsigned i = 0; i < repeats; ++i ) {
        if ( !execute() ) __builtin_trap();
        asm volatile("" : : "g"(out) : "memory");
      }
      return now() - start;
    };
    if ( !samples ) {
      loop(1);
      unsigned bins = op == operation::r2c ? n / 2 + 1 : count;
      return dump(out, bins * (real ? sizeof(F) : sizeof(complex<F>))) ? 0 : 1;
    }
    loop(8);
    if ( !iterations ) {
      iterations = 1;
      while ( loop(iterations) < 2000000 && iterations < (1u << 24) ) iterations *= 2;
    }
    for ( unsigned i = 0; i < samples; ++i ) {
      auto ns = loop(iterations);
#ifdef FFT_BENCH_MICRON
      micron::io::println(iterations, ",", ns);
#else
      std::printf("%u,%lld\n", iterations, static_cast<long long>(ns));
#endif
    }
    return 0;
  }
};

static bool
equal(const char *a, const char *b)
{
  while ( *a && *a == *b ) ++a, ++b;
  return *a == *b;
}

static unsigned
number(const char *s)
{
  unsigned value = 0;
  if ( !*s ) return ~0u;
  for ( ; *s; ++s ) {
    if ( *s < '0' || *s > '9' || value > 100000000u ) return ~0u;
    value = value * 10 + unsigned(*s - '0');
  }
  return value;
}
}      // namespace vs

// operation precision length samples and optional iterations
// zero samples writes the full binary result
int
main(int argc, char **argv)
{
  using namespace vs;
  if ( argc != 5 && argc != 6 ) return 2;
  unsigned n = number(argv[3]), samples = number(argv[4]), iters = argc == 6 ? number(argv[5]) : 0;
  if ( !n || n > capacity || samples > 1000 || iters > 1000000000 ) return 2;
  for ( unsigned i = 0; i < sizeof(names) / sizeof(*names); ++i ) {
    if ( !equal(argv[1], names[i]) ) continue;
    auto op = operation(i);
    if ( op == operation::dct1 && n == 1 ) return 2;
    if ( (op == operation::square || op == operation::dht2d) && n > capacity / n ) return 2;
    if ( equal(argv[2], "f32") ) return benchmark<float>{ op, n, samples, iters }.run();
    if ( equal(argv[2], "f64") ) return benchmark<double>{ op, n, samples, iters }.run();
  }
  return 2;
}
