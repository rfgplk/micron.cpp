//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/rng.hpp"
#include "../_math_bench.hpp"

namespace
{
using namespace micron::math::rng;

constexpr u64 seed = 0x4f1bbcdcbe293d67ULL;
constexpr usize block = 1024;
constexpr usize draws = 65536;
constexpr auto initial = xoshiro256ss::from_seed(seed);

template<class T>
u64
bits(T x)
{
  if constexpr ( micron::is_integral_v<T> )
    return u64(x);
  else
    return micron::math::ieee::to_bits(x);
}

struct suite {
  const char *filter;
  bool matched = false;

  template<class Engine, class Fn>
  [[gnu::noinline]] void
  measure(const char *name, const Engine &start, usize count, usize width, Fn run)
  {
    if ( filter ) {
      usize i = 0;
      while ( name[i] && name[i] == filter[i] ) ++i;
      if ( name[i] || filter[i] ) return;
      count *= 8;
    }
    matched = true;
    u64 times[7]{};
    u64 check = 0;
    for ( usize sample = 0; sample < 9; ++sample ) {
      auto g = start;
      asm volatile("" : "+m"(g));
      const u64 begin = math_bench::now();
      u64 sum = run(g, count);
      asm volatile("" : "+r"(sum) : : "memory");
      const u64 elapsed = math_bench::now() - begin;
      if ( sample && sum != check ) __builtin_trap();
      check = sum;
      if ( sample >= 2 ) times[sample - 2] = elapsed;
    }
    const u64 items = count * width;
    micron::io::println(name, ",", items, ",", micron::math::median(times, times + 7) * 1000 / items, ",", check);
  }

  template<class Fn, class Engine = xoshiro256ss>
  void
  scalar(const char *name, Fn draw, usize count = draws, const Engine &start = initial)
  {
    measure(name, start, count, 1, [&](Engine &g, usize n) {
      u64 sum = 0;
      for ( usize i = 0; i < n; ++i ) sum += bits(draw(g));
      return sum;
    });
  }

  template<class T, class Fn, class Engine = xoshiro256ss>
  void
  bulk(const char *name, Fn fill, const Engine &start = initial)
  {
    alignas(64) T out[block];
    measure(name, start, draws / block, block, [&](Engine &g, usize n) {
      u64 sum = 0;
      for ( usize i = 0; i < n; ++i ) {
        fill(out, g);
        asm volatile("" : : "m"(out));
        sum += bits(out[i % block]);
      }
      return sum;
    });
  }

  template<class Engine>
  void
  engine(const char *next, const char *generate, const Engine &start)
  {
    scalar(next, [](Engine &g) { return g.next(); }, draws, start);
    bulk<typename Engine::result_type>(generate, [](auto *out, Engine &g) { g.generate(out, block); }, start);
  }

  template<class T>
  void
  bounded(const char *name, T hi)
  {
    // NOTE: hide the bound from constant propagation outside the timed loop
    asm volatile("" : "+m"(hi));
    bulk<T>(name, [hi](T *out, auto &g) { fill::fill_uniform_int(out, block, g, T(0), hi); });
  }
};
}      // namespace

int
main(int argc, char **argv)
{
  suite bench{ argc > 1 ? argv[1] : nullptr };
  micron::io::println("case,items_per_sample,ps_per_item,checksum");
  bench.engine("splitmix64", "generate_splitmix64", splitmix64(seed));
  bench.engine("xoshiro256ss", "generate_xoshiro256ss", initial);
  bench.engine("xoshiro128ss", "generate_xoshiro128ss", xoshiro128ss::from_seed(seed));
  bench.engine("pcg64", "generate_pcg64", pcg64::make(seed, 17));
  bench.engine("mt19937", "generate_mt19937", mt19937::from_seed(seed));
  bench.engine("mwc64", "generate_mwc64", mwc64::from_seed(seed));
  bench.engine("lcg64", "generate_lcg64", lcg64(seed));
  bench.scalar(
      "jump256",
      [](auto &g) {
        g.jump();
        return g.s[0];
      },
      draws / 128);
  bench.scalar("uniform_f32", [](auto &g) { return dist::uniform_real<f32>(g); });
  bench.scalar("uniform_f64", [](auto &g) { return dist::uniform_real<f64>(g); });
  bench.scalar("open_f64", [](auto &g) { return dist::uniform_open_real<f64>(g); });
  bench.scalar("uniform_u32", [](auto &g) { return dist::uniform_uint_below<u32>(g, 1000000000); });
  bench.scalar("uniform_u64", [](auto &g) { return dist::uniform_uint_below<u64>(g, 1000000000000ULL); });
  bench.scalar("bernoulli", [](auto &g) { return dist::bernoulli(g, 0.125); });
  bench.scalar("normal", [](auto &g) { return dist::normal(g); });
  bench.scalar("exponential", [](auto &g) { return dist::exp_dist(g, 1.5); }, draws / 4);
  bench.scalar("poisson_3", [](auto &g) { return dist::poisson(g, 3.0); }, draws / 8);
  bench.scalar("poisson_40", [](auto &g) { return dist::poisson(g, 40.0); }, draws / 16);
  bench.scalar("cached_3", dists::poisson_dist<>(3.0));
  bench.scalar("cached_40", dists::poisson_dist<>(40.0), draws / 16);
  bench.scalar("cached_1000", dists::poisson_dist<>(1000.0), draws / 16);
  bench.scalar("binomial_direct", dists::binomial_dist<>(16, 0.35));
  bench.scalar("binomial_invert", dists::binomial_dist<>(100000, 0.00005), draws / 4);
  bench.scalar("binomial_btrd", dists::binomial_dist<>(10000, 0.01), draws / 16);
  bench.scalar("binomial_half", dists::binomial_dist<>(100, 0.5));
  bench.scalar("geometric", dists::geometric_dist<>(0.01), draws / 4);
  bench.scalar("gamma", dists::gamma_dist<>(2.0, 3.0), draws / 4);
  bench.scalar("beta", dists::beta_dist<>(2.0, 5.0), draws / 8);
  bench.scalar("chi2", dists::chi2_dist<>(10.0), draws / 4);
  bench.scalar("student_t", dists::student_t_dist<>(10.0), draws / 8);
  bench.scalar("f", dists::f_dist<>(5.0, 10.0), draws / 8);
  bench.scalar("lognormal", dists::lognormal_dist<>(0.25, 1.25), draws / 4);
  bench.scalar("weibull", dists::weibull_dist<>(2.0, 1.5), draws / 8);
  bench.scalar("cauchy", dists::cauchy_dist<>(0.0, 1.0), draws / 4);
  bench.scalar("negative_binomial", dists::negative_binomial_dist<>(5.0, 0.4), draws / 16);
  constexpr f64 alpha[] = { 0.5, 1.5, 3.0 };
  bench.scalar(
      "dirichlet",
      [d = dists::dirichlet_dist<f64, 3>(alpha)](auto &g) {
        f64 out[3];
        d(g, out);
        asm volatile("" : : "m"(out));
        return out[0];
      },
      draws / 16);

  bench.bulk<u8>("fill_bytes", [](auto *out, auto &g) { fill::fill_bytes(out, block, g); });
  bench.bulk<f32>("fill_f32", [](auto *out, auto &g) { fill::fill_uniform(out, block, g); });
  bench.bulk<f64>("fill_f64", [](auto *out, auto &g) { fill::fill_uniform(out, block, g); });
  bench.bulk<f64>("fill_range", [](auto *out, auto &g) { fill::fill_uniform<f64>(out, block, g, -2.0, 3.0); });
  bench.bulk<f32>("fill_normal_f32", [](auto *out, auto &g) { fill::fill_normal(out, block, g); });
  bench.bulk<f64>("fill_normal_f64", [](auto *out, auto &g) { fill::fill_normal(out, block, g); });
  bench.bulk<i32>("fill_i32_const", [](auto *out, auto &g) { fill::fill_uniform_int(out, block, g, -1000000, 1000000); });
  bench.bounded<u32>("fill_u32_small", 999);
  bench.bounded<u32>("fill_u32_pow2", 0x7fffffffu);
  bench.bounded<u32>("fill_u32_reject", 0x80000000u);
  bench.bounded<u64>("fill_u64_small", 999);
  bench.bounded<u64>("fill_u64_pow2", 0x7fffffffffffffffULL);
  bench.bounded<u64>("fill_u64_wide", 0xfffffffffffffffeULL);
  bench.bounded<u64>("fill_u64_reject", 0x8000000000000000ULL);
  bench.bulk<u32>("permutation", [](auto *out, auto &g) { dists::permutation(out, block, g); });
  return bench.matched ? 0 : 2;
}
