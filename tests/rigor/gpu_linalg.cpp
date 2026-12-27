//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/linalg/gpu/ops.hpp>

namespace la = micron::math::linalg::gpu;

template<class T>
void
close_to(T x, double expected)
{
  double e = x - expected;
  double tol = (sizeof(T) == 4 ? 2e-5 : 2e-12) * (1 + (expected < 0 ? -expected : expected));
  require_true(e >= -tol && e <= tol);
}

template<class T, usize W>
void
sweep(cl::device &dev)
{
  sb::test_case("vector batches with row padding and incomplete reduction groups");
  la::plan<T, W> p(dev);
  la::buffer<T> a, b, c;
  constexpr usize cap = 65537;
  check(a.allocate(dev, cap));
  check(b.allocate(dev, cap));
  check(c.allocate(dev, cap));
  micron::vector<T> x(cap, 0), y(cap, 0), z(cap, 0);
  u32 state = 0x5ba62391;
  auto next = [&] { return state = 1664525u * state + 1013904223u; };
  constexpr usize edges[]{ 1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17, 31, 32, 33, 49, 63, 64, 65, 127, 128, 129, 257, 513, 1003 };
  for ( usize n : edges ) {
    const usize m = 3 + next() % 50, lda = n + next() % 5, ldb = n + next() % 3, ldc = n + 3;
    const usize size = m * ldc;
    for ( usize i = 0; i < cap; ++i ) {
      x[i] = i < lda ? 0 : T(i32(next() % 47) - 23) / T(16);
      y[i] = T(next() % 19 + 1) / T(16);
    }
    check(a.write(dev, x.data(), cap));
    check(b.write(dev, y.data(), cap));
    la::view left(a, m, n, lda), right(b, m, n, ldb), out(c, m, n, ldc);
    auto verify = [&](usize mode) {
      check(c.read(dev, z.data(), size));
      for ( usize i = 0; i < m; ++i ) {
        double dot{}, sq{}, den{};
        for ( usize j = 0; j < n; ++j ) {
          const double u = x[i * lda + j], v = y[i * ldb + j];
          dot += u * v;
          sq += u * u;
          den += v * v;
        }
        double norm = __builtin_sqrt(sq);
        for ( usize j = 0; j < n; ++j ) {
          const double u = x[i * lda + j], v = y[i * ldb + j];
          const double ref = mode == 0   ? (sq ? u / norm : 0)
                             : mode == 1 ? dot / den * v
                             : mode == 2 ? u - 2 * dot * v
                                         : double(x[i]) * y[j];
          close_to(z[i * ldc + j], ref);
        }
        for ( usize j = n; j < ldc; ++j ) require_true(z[i * ldc + j] == T(-77));
      }
    };
    check(dev.fill(c.storage(), T(-77), size * sizeof(T)));
    check(la::normalize(p, left, out));
    verify(0);
    check(la::project(p, left, right, out));
    verify(1);
    check(la::reflect(p, left, right, out));
    verify(2);
    check(la::outer(p, a, b, out));
    verify(3);

    check(la::lerp(p, a, b, c, size, T(0.25)));
    check(c.read(dev, z.data(), size));
    for ( usize j = 0; j < size; ++j ) close_to(z[j], 0.75 * x[j] + 0.25 * y[j]);

    check(la::normalize(p, left, left));
    check(a.read(dev, z.data(), m * lda));
    for ( usize i = 0; i < m; ++i ) {
      double squared{};
      for ( usize j = 0; j < n; ++j ) squared += double(z[i * lda + j]) * z[i * lda + j];
      close_to(T(squared), i ? 1 : 0);
      for ( usize j = n; j < lda; ++j ) require_true(z[i * lda + j] == x[i * lda + j]);
    }
    check(la::project(p, right, right, right));
    check(b.read(dev, z.data(), m * ldb));
    for ( usize i = 0; i < m * ldb; ++i ) close_to(z[i], y[i]);
  }
  sb::end_test_case();
}

template<class T>
void
limits(cl::device &dev)
{
  sb::test_case("scaled row norms avoid square overflow and underflow");
  la::plan<T> p(dev);
  la::buffer<T> a, b;
  constexpr usize cap = 4 * 129;
  check(a.allocate(dev, cap));
  check(b.allocate(dev, cap));
  for ( usize n : { 2u, 3u, 4u, 16u, 129u } ) {
    T x[cap]{};
    const T big = micron::numeric_limits<T>::max() / T(8);
    const T small = sizeof(T) == 4 ? T(1e-30) : T(1e-200);
    x[0] = big * 3;
    x[1] = -big * 4;
    x[n] = -small * 3;
    x[n + 1] = small * 4;
    x[3 * n + 1] = static_cast<T>(__builtin_nan(""));
    check(a.write(dev, x, 4 * n));
    check(la::normalize(p, la::view(a, 4, n), la::view(b, 4, n)));
    check(b.read(dev, x, 4 * n));
    close_to(x[0], 0.6);
    close_to(x[1], -0.8);
    close_to(x[n], -0.6);
    close_to(x[n + 1], 0.8);
    for ( usize j = 2 * n; j < 3 * n; ++j ) require_true(x[j] == T(0));
    for ( usize j = 3 * n; j < 4 * n; ++j ) require_true(__builtin_isnan(x[j]));
  }
  const auto stats = dev.stats();
  la::view empty(a, 0, 9), same(a, 3, 4), other(b, 3, 4);
  check(la::normalize(p, empty, empty));
  check(la::outer(p, a, a, empty));
  require_true(la::outer(p, a, b, same) == cl::copy_overlap);
  require_true(la::project(p, empty, same, other) == cl::invalid_value);
  require_true(la::normalize(p, same, la::view(a, 3, 4, 5)) == cl::invalid_value);
  require_true(la::reflect(p, same, la::view(a, 3, 4, 300), other) == cl::invalid_value);
  require_true(la::lerp(p, a, b, b, cap + 1, 0) == cl::invalid_value);
  require_true(dev.stats().dispatches == stats.dispatches);
  sb::end_test_case();
}

int
main()
{
  cl::device dev;
  open_device(dev);
  sweep<float, 128>(dev);
  sweep<f32, 8>(dev);
  limits<float>(dev);
  if ( dev.info().limits.fp64 ) {
    sweep<double, 64>(dev);
    limits<double>(dev);
  }
  return 1;
}
