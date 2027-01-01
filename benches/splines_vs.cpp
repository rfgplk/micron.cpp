//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#if defined(VS_BOOST)
#include <boost/math/interpolators/cubic_hermite.hpp>
#include <boost/math/interpolators/makima.hpp>
#include <boost/math/interpolators/pchip.hpp>
#include <boost/math/interpolators/quintic_hermite.hpp>
#include <vector>
#elif defined(VS_EIGEN)
#include <unsupported/Eigen/Splines>
#elif defined(VS_GSL)
#include <gsl/gsl_spline.h>
#else
#include <micron/math/splines.hpp>
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#if defined(VS_BOOST) || defined(VS_EIGEN) || defined(VS_GSL)
using real = double;
#else
using real = f64;
#endif

namespace
{
constexpr int n = 257;
constexpr int count = 2048;
alignas(64) real x[n], y[n], d1[n], d2[n], knots[n + 4];
alignas(64) real shuffled[count], ordered[count], out[count];
int passes;

uint64_t
now()
{
  timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return uint64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
}

template<typename Fn>
void
measure(const char *family, const char *path, Fn fn)
{
  real *sets[] = { shuffled, ordered };
  for ( auto *q : sets ) {
    auto run = [&] {
      if constexpr ( requires { fn(q, out); } )
        fn(q, out);
      else
        for ( int i = 0; i < count; ++i ) out[i] = fn(q[i]);
      asm volatile("" : : "m"(out) : "memory");
    };
    for ( int i = 0; i < 4; ++i ) run();
    const auto start = now();
    for ( int i = 0; i < passes; ++i ) run();
    const auto elapsed = now() - start;
    printf("%s,%s,%s,%.8f", family, path, q == shuffled ? "random" : "sorted", double(elapsed) / (passes * double(count)));
    if ( passes == 1 )
      for ( double v : out ) printf(",%.17g", v);
    putchar('\n');
  }
}

void
benchmark()
{
#if defined(VS_BOOST)
  using namespace boost::math::interpolators;
  using data = std::vector<double>;
  auto copy = [](const double *p) { return data(p, p + n); };
  auto slope = [](int i) { return (y[i + 1] - y[i]) / (x[i + 1] - x[i]); };
  auto endpoint = [&](int i, int j) {
    const double h = x[i + 1] - x[i], k = x[j + 1] - x[j];
    return ((2 * h + k) * slope(i) - h * slope(j)) / (h + k);
  };
  measure("pchip", "scalar", pchip<data>(copy(x), copy(y), endpoint(0, 1), endpoint(n - 2, n - 3)));
  measure("makima", "scalar", makima<data>(copy(x), copy(y)));
  measure("hermite3", "scalar", cubic_hermite<data>(copy(x), copy(y), copy(d1)));
  measure("hermite5", "scalar", quintic_hermite<data>(copy(x), copy(y), copy(d1), copy(d2)));
#elif defined(VS_EIGEN)
  using spline = Eigen::Spline<double, 1, 3>;
  const spline s(Eigen::Map<const spline::KnotVectorType>(knots, n + 4), Eigen::Map<const spline::ControlPointVectorType>(y, 1, n));
  measure("bspline3", "scalar", [&](double t) { return s(t)[0]; });
#elif defined(VS_GSL)
  auto cell = [&](const char *family, const gsl_interp_type *type) {
    auto *s = gsl_spline_alloc(type, n);
    auto *acc = gsl_interp_accel_alloc();
    if ( !s || !acc || gsl_spline_init(s, x, y, n) ) abort();
    measure(family, "scalar", [&](double t) { return gsl_spline_eval(s, t, acc); });
    gsl_interp_accel_free(acc);
    gsl_spline_free(s);
  };
  cell("linear", gsl_interp_linear);
  cell("natural", gsl_interp_cspline);
  cell("akima", gsl_interp_akima);
#else
  using namespace micron::math::splines;
  using slice = micron::raw_slice<const real>;
  const slice xs{ x, n }, ys{ y, n };
  auto cell = [&](const char *family, const auto &s) {
    measure(family, "scalar", [&](real t) { return evaluate(s, t); });
    measure(family, "batch", [&](const real *q, real *dst) { evaluate(s, q, dst, count); });
  };
  cell("linear", make_linear<real>(xs, ys));
  cell("natural", make_cubic<real>(xs, ys));
  cell("akima", make_akima<real>(xs, ys));
  cell("pchip", make_pchip<real>(xs, ys));
  cell("makima", make_akima<real>(xs, ys, akima_kind::makima));
  cell("hermite3", make_cubic_hermite<real>(xs, ys, { d1, n }));
  cell("hermite5", make_quintic_hermite<real>(xs, ys, { d1, n }, { d2, n }));
  cell("bspline3", make_bspline_from_ctrl<real>({ knots, n + 4 }, ys, 3));
#endif
}
}      // namespace

int
main(int argc, char **argv)
{
  passes = argc == 2 ? atoi(argv[1]) : 128;
  if ( passes < 1 ) return 2;
  for ( int i = 0; i < n; ++i ) {
    const double u = double(i) / (n - 1);
    x[i] = u * (0.5 + 0.5 * u);
    const double z = x[i] - 0.5;
    y[i] = 1 + z * (1 - 2 * z * z);
    d1[i] = 1 - 6 * z * z;
    d2[i] = -12 * z;
  }
  for ( int i = 0; i < n + 4; ++i ) knots[i] = i < 4 ? 0 : i >= n ? 1 : double(i - 3) / (n - 3);
  uint64_t seed = 0x4609b1d1b6956819ULL;
  for ( int i = 0; i < count; ++i ) {
    seed = seed * 6364136223846793005ULL + 1;
    shuffled[i] = double(seed >> 11) * 0x1p-53;
    ordered[i] = (i + 0.5) / count;
  }
  benchmark();
}
