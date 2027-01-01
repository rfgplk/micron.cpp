//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include <benches/_math_bench.hpp>
#include <micron/math/mk.hpp>

namespace
{
namespace math = micron::math;
namespace bits = math::mkbits;
constexpr usize count = 1024;

template<typename F>
[[gnu::always_inline]] inline F
root(F x, int n)
{
#if defined(MICRON_BENCH_BEFORE)
  return bits::pow_ns::pow(x, F(1) / F(n));
#else
  return math::nth_root(x, n);
#endif
}

template<typename F> struct suite {
  const char *filter;
  alignas(64) F in[count], out[count];
  int degree[count];
  bool matched = false;

  explicit suite(const char *name) : filter(name)
  {
    u64 seed = 0x184b9e57c73a8d1bULL;
    for ( usize i = 0; i < count; ++i ) {
      seed = seed * 6364136223846793005ULL + 1;
      if constexpr ( micron::is_integral_v<F> )
        in[i] = F(seed);
      else
        in[i] = F(0.125 + 7.875 * f64(seed >> 11) * 0x1p-53);
      seed = seed * 6364136223846793005ULL + 1;
      degree[i] = 5 + int(seed >> 59);
    }
  }

  template<typename V, typename Fn>
  [[gnu::noinline]] void
  measure(const char *name, Fn fn)
  {
    if ( filter ) {
      usize i = 0;
      while ( name[i] && name[i] == filter[i] ) ++i;
      if ( name[i] || filter[i] ) return;
    }
    matched = true;
    const usize passes = filter ? 256 : 16;
    constexpr usize width = sizeof(V) / sizeof(F);
    static_assert(count % width == 0);
    u64 elapsed[7];
    i64 checksum = 0;
    for ( usize round = 0; round < 9; ++round ) {
      const auto begin = math_bench::now();
      for ( usize pass = 0; pass < passes; ++pass ) {
        // keep scalar and explicit packet measurements separate
#if defined(__micron_compiler_gcc)
#pragma GCC novector
#elif defined(__micron_compiler_clang)
#pragma clang loop vectorize(disable)
#endif
        for ( usize i = 0; i < count; i += width ) {
          V x;
          __builtin_memcpy(&x, in + i, sizeof(V));
          const V y = fn(x, i);
          __builtin_memcpy(out + i, &y, sizeof(V));
        }
        asm volatile("" : : "m"(out) : "memory");
      }
      const auto duration = math_bench::now() - begin;
      f64 sum = 0;
      for ( auto value : out ) sum += value;
      if ( !math::ieee::is_finite(sum) ) __builtin_trap();
      const i64 check = i64(sum * 16);
      if ( round && check != checksum ) __builtin_trap();
      checksum = check;
      if ( round >= 2 ) elapsed[round - 2] = duration;
    }
    const usize items = passes * count;
    micron::io::println(name, ",", items, ",", math::median(elapsed, elapsed + 7) * 1000 / items, ",", checksum);
  }

  bool
  run()
  {
    constexpr bool single = sizeof(F) == 4;
#define CASE(V, NAME, EXPR) measure<V>(single ? NAME "_f32" : NAME "_f64", [&](V x, [[maybe_unused]] usize i) { return EXPR; })
    CASE(F, "sqrt", math::fsqrt(x));
    CASE(F, "rsqrt", math::frsqrt(x));
    CASE(F, "rsqrt_fast", bits::sqrt_ns::rsqrt(x, math::policy::fast));
    if constexpr ( single )
      CASE(F, "cbrt", math::cbrt(x));
    else
      CASE(F, "cbrt", math::cbrtd(x));
    CASE(F, "cbrt_kernel", bits::sqrt_ns::cbrt(x));
    CASE(F, "root4", root(x, 4));
    CASE(F, "root5", root(x, 5));
    CASE(F, "root_variable", root(x, degree[i]));
    CASE(F, "log", bits::log_ns::log(x));
    CASE(F, "log_cr", math::cr::log(x));
    CASE(F, "log2", bits::log_ns::log2(x));
    CASE(F, "log10", bits::log_ns::log10(x));
    CASE(F, "log1p", bits::log_ns::log1p(x));

#if defined(__micron_math_packed) && !defined(__micron_simd_generic)
#if defined(__micron_x86_avx2)
    if constexpr ( single )
      packed<micron::simd::f256>();
    else
      packed<micron::simd::d256>();
#elif defined(__micron_arch_arm32)
    if constexpr ( single ) packed<micron::simd::f128>();
#else
    if constexpr ( single )
      packed<micron::simd::f128>();
    else
      packed<micron::simd::d128>();
#endif
#endif
    return matched;
  }

#if defined(__micron_math_packed) && !defined(__micron_simd_generic)
  template<typename V>
  void
  packed()
  {
    constexpr bool single = sizeof(F) == 4;
    CASE(V, "vsqrt", math::mk::sqrt(x));
    CASE(V, "vrsqrt", math::mk::rsqrt(x));
    CASE(V, "vlog", math::mk::log(x));
    CASE(V, "vlog2", math::mk::log2(x));
    CASE(V, "vlog10", math::mk::log10(x));
#if defined(MICRON_BENCH_BEFORE)
    // NOTE: the previous revision provided only scalar kernels for these operations
    CASE(F, "vcbrt", bits::sqrt_ns::cbrt(x));
    CASE(F, "vroot4", root(x, 4));
    CASE(F, "vroot5", root(x, 5));
    CASE(F, "vlog1p", bits::log_ns::log1p(x));
#else
    CASE(V, "vcbrt", math::mk::cbrt(x));
    CASE(V, "vroot4", math::mk::nth_root(x, 4));
    CASE(V, "vroot5", math::mk::nth_root(x, 5));
    CASE(V, "vlog1p", math::mk::log1p(x));
#endif
  }
#endif
#undef CASE
};
}      // namespace

int
main(int argc, char **argv)
{
  const auto *name = argc > 1 ? argv[1] : nullptr;
  micron::io::println("case,items_per_sample,ps_per_item,checksum");
  const bool single = suite<f32>(name).run();
  const bool twice = suite<f64>(name).run();
  suite<u64> integer(name);
  integer.measure<u64>("sqrt_u64", [](u64 x, usize) { return math::fsqrt(x); });
  return single || twice || integer.matched ? 0 : 2;
}
