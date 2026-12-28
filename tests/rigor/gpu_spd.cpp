//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/linalg/gpu/spd.hpp>

namespace la = micron::math::linalg::gpu;

template<class T, usize W>
void
sweep(cl::device &dev)
{
  sb::test_case("blocked cholesky recovers seeded factors solves multiple columns and inverts");
  la::plan<T, W> p(dev);
  la::buffer<T> a, l, x;
  constexpr usize cap = 160 * 160;
  for ( auto *buf : { &a, &l, &x } ) check(buf->allocate(dev, cap));
  micron::vector<T> u(cap, 0), v(cap, 0), out(cap, 0), rhs(cap, 0);
  u32 state = 0x5ca1ed21;
  auto next = [&] { return state = state * 1664525u + 1013904223u; };
  auto sample = [&] { return T(i32(next() % 13) - 6) / T(128); };
  auto close = [&](double value, double ref) {
    const double tol = (sizeof(T) == 4 ? 5e-5 : 1e-12) * (1 + __builtin_fabs(ref));
    require_true(__builtin_fabs(value - ref) <= tol);
  };
  bool spd{};
  for ( usize n : { 1u, 2u, 7u, 15u, 16u, 17u, 31u, 32u, 33u, 65u, 131u } ) {
    const usize lda = n + next() % 3, ld = n + 3, h = 1 + next() % 9;
    la::view input(a, n, n, lda), factor(l, n, n, ld), inverse(x, n, n, ld);
    for ( usize i = 0; i < n; ++i )
      for ( usize j = 0; j < n; ++j ) v[i * ld + j] = i < j ? T{} : i == j ? T(2) : sample();
    auto matrix = [&](usize i, usize j) { return i >= j ? u[i * lda + j] : u[j * lda + i]; };
    for ( usize i = 0; i < n; ++i )
      for ( usize j = 0; j < lda; ++j ) {
        T s{};
        if ( j <= i )
          for ( usize k = 0; k <= j; ++k ) s += v[i * ld + k] * v[j * ld + k];
        u[i * lda + j] = i < j ? T(__builtin_nan("")) : s;
      }
    check(a.write(dev, u.data(), n * lda));
    check(dev.fill(l.storage(), T(-3), cap * sizeof(T)));
    check(la::chol(p, input, factor, spd));
    require_true(spd);
    check(l.read(dev, out.data(), n * ld));
    for ( usize i = 0; i < n * ld; ++i ) close(out[i], i % ld < n ? v[i] : T(-3));
    for ( usize i = 0; i < n * (h + 1); ++i ) rhs[i] = sample();
    check(x.write(dev, rhs.data(), n * (h + 1)));
    check(la::chol_solve(p, factor, la::view(x, n, h, h + 1)));
    check(x.read(dev, out.data(), n * (h + 1)));
    for ( usize i = 0; i < n; ++i ) {
      for ( usize j = 0; j < h; ++j ) {
        double s{};
        for ( usize k = 0; k < n; ++k ) s += double(matrix(i, k)) * out[k * (h + 1) + j];
        close(s, rhs[i * (h + 1) + j]);
      }
      require_true(out[i * (h + 1) + h] == rhs[i * (h + 1) + h]);
    }
    check(x.write(dev, rhs.data(), n));
    check(la::chol_solve(p, factor, x));
    check(x.read(dev, out.data(), n));
    for ( usize i = 0; i < n; ++i ) {
      double s{};
      for ( usize k = 0; k < n; ++k ) s += double(matrix(i, k)) * out[k];
      close(s, rhs[i]);
    }
    check(dev.fill(x.storage(), T(-1), cap * sizeof(T)));
    check(la::inv_sympd(p, input, factor, inverse, spd));
    require_true(spd);
    check(x.read(dev, out.data(), n * ld));
    for ( usize i = 0; i < n; ++i )
      for ( usize j = 0; j < ld; ++j ) {
        if ( j >= n ) {
          require_true(out[i * ld + j] == -1);
          continue;
        }
        double s{};
        for ( usize k = 0; k < n; ++k ) s += double(matrix(i, k)) * out[k * ld + j];
        close(s, i == j);
      }
    T result{};
    check(la::log_det_sympd(p, input, input, result, spd));
    require_true(spd);
    close(result, 1.3862943611198906188 * n);
    check(a.read(dev, out.data(), n * lda));
    for ( usize i = 0; i < n; ++i )
      for ( usize j = 0; j < n; ++j ) close(out[i * lda + j], v[i * ld + j]);
    const T save = u[0];
    u[0] = 0;
    check(a.write(dev, u.data(), n * lda));
    check(la::chol(p, input, factor, spd));
    require_true(!spd);
    u[0] = save;
    u[(n - 1) * (lda + 1)] = -1;
    check(a.write(dev, u.data(), n * lda));
    check(la::inv_sympd(p, input, factor, inverse, spd));
    require_true(!spd);
    check(la::log_det_sympd(p, input, factor, result, spd));
    require_true(!spd && result == 0);
  }
  for ( usize n : { 2u, 17u, 33u } ) {
    const usize ld = n + 2;
    la::view input(a, n, n, ld), factor(l, n, n, ld), inverse(x, n, n, ld);
    for ( usize i = 0; i < n * ld; ++i ) u[i] = i / ld == i % ld ? T(2) : T{};
    u[(n - 1) * ld] = T(2);
    check(a.write(dev, u.data(), n * ld));
    check(dev.fill(x.storage(), T(-7), n * ld * sizeof(T)));
    check(la::inv_sympd(p, input, factor, inverse, spd));
    require_true(!spd);
    check(x.read(dev, out.data(), n * ld));
    for ( usize i = 0; i < n * ld; ++i ) require_true(out[i] == T(-7));
    T value = 1;
    check(la::log_det_sympd(p, input, input, value, spd));
    require_true(!spd && !value);
    u[(n - 1) * ld] = 0;
    u[(n - 1) * (ld + 1)] = T(1e-30);
    check(a.write(dev, u.data(), n * ld));
    check(la::chol(p, input, factor, spd));
    require_true(spd);
    require_true(la::chol(p, input, factor, spd, -1) == cl::invalid_value);
    require_true(la::chol(p, input, factor, spd, __builtin_nan("")) == cl::invalid_value);
    check(la::chol(p, input, factor, spd, 0));
    require_true(spd);
  }
  la::view empty(a, 0, 0), square(a, 5, 5), rect(x, 5, 6), aux(l, 5, 5);
  check(la::chol(p, empty, empty, spd));
  require_true(spd);
  for ( T pivot : { T{}, T(__builtin_nan("")), T(__builtin_inf()) } ) {
    check(a.write(dev, &pivot, 1));
    check(la::chol(p, square, aux, spd));
    require_true(!spd);
  }
  require_true(la::chol(p, square, la::view(a, 5, 5, 6), spd) == cl::copy_overlap);
  require_true(la::chol(p, square, rect, spd) == cl::invalid_value);
  require_true(la::chol_solve(p, square, square) == cl::copy_overlap);
  require_true(la::inv_sympd(p, square, aux, aux, spd) == cl::copy_overlap);
  require_true(la::inv_sympd(p, square, aux, rect, spd) == cl::invalid_value);
  sb::end_test_case();
}

int
main()
{
  cl::device dev;
  open_device(dev);
  sweep<float, 128>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 32>(dev);
  return 1;
}
