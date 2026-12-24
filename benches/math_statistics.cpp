//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../src/math/discrete_distributions.hpp"
#include "../src/math/inference.hpp"
#include "../src/math/round_decimal.hpp"
#include "_math_bench.hpp"

namespace
{
using namespace micron::math;
namespace st = micron::math::statistics;
using namespace math_bench;
alignas(64) f64 x[n], y[n], scratch[n];
}      // namespace

int
main()
{
  u32 state = 0x5634ae05;
  for ( usize i = 0; i < n; ++i ) {
    state = state * 1664525u + 1013904223u;
    x[i] = f64(1 + state % 65534) / 65536;
    y[i] = 3 * x[i] + (i % 7);
  }
  measure("standardize", 65536, [](usize i) { return st::standardize(x[i], .5, .25); });
  measure("central_moments[256]", 2048, [](usize) { return st::central_moments<f64>({ x, n }).excess_kurtosis(); });
  f64 upper[n];
  for ( usize i = 0; i < n; ++i ) upper[i] = y[i] / 9;
  st::frequency_edge<f64> edges[32];
  u64 counts[33];
  f64 sorted[32];
  for ( usize i = 0; i < 32; ++i ) sorted[i] = f64(i + 1) / 33;
  measure("frequency.sorted[256,32]", 2048, [&](usize i) {
    if ( !st::frequency<f64>({ x, n }, { sorted, 32 }, { counts, 33 }, { edges, 32 }) ) __builtin_trap();
    return f64(counts[i % 33]);
  });
  measure("frequency[256,32]", 2048, [&](usize i) {
    if ( !st::frequency<f64>({ x, n }, { upper + i % (n - 31), 32 }, { counts, 33 }, { edges, 32 }) ) __builtin_trap();
    return f64(counts[i % 33]);
  });
  measure("trimmed_mean[256]", 2048, [](usize i) {
    for ( usize k = 0; k < n; ++k ) scratch[k] = x[k];
    return st::trimmed_mean(scratch, scratch + n, x[i]);
  });
  measure("normal_cumulative", 65536, [](usize i) { return st::normal_cumulative(8 * x[i] - 4); });
  measure("normal_quantile", 8192, [](usize i) { return st::normal_quantile(x[i]); });
  measure("binomial_quantile", 8192, [](usize i) { return st::binomial_quantile(x[i], 100, .375); });
  measure("poisson_quantile", 8192, [](usize i) { return st::poisson_quantile(x[i], 24); });
  measure("round_decimal", 32768, [](usize i) { return round_decimal(x[i] * 100, 2); });
  measure("moments[256]", 2048, [](usize) { return st::moments<f64>({ x, n }, { y, n }).slope(); });
  measure("z_test[256]", 2048, [](usize i) { return st::z_test({ x, n }, x[i]); });
  measure("mode[256]", 2048, [](usize) {
    for ( usize k = 0; k < n; ++k ) scratch[k] = u32(x[k] * 32);
    return st::mode<f64>({ scratch, n });
  });
  measure("quantile[256]", 2048, [](usize i) {
    for ( usize k = 0; k < n; ++k ) scratch[k] = x[k];
    return quantile(scratch, scratch + n, x[i]);
  });
  return 0;
}
