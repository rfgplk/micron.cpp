//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/numeric.hpp>
#include <micron/math/statistics/gpu/statistics.hpp>
namespace s = micron::math::statistics;

template<class T, usize W>
void
sweep(cl::device &dev)
{
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> x, y;
  gpu::buffer<u64> out;
  constexpr usize cap = 300019;
  micron::vector<T> u(cap), v(cap);
  micron::vector<u64> counts(1056), expected(1056);
  check(x.allocate(dev, cap));
  check(y.allocate(dev, cap));
  check(out.allocate(dev, 1056));
  u32 seed = 0x9efe36b7;
  auto sample = [&]() {
    seed = 1664525u * seed + 1013904223u;
    return T(i32((seed >> 13) % 251) - 125);
  };
  s::sample_moments<T> r;
  s::paired_moments<T> pair;
  check(s::gpu::central_moments(p, x, 0, r));
  require_true(!r.count);
  require_true(s::gpu::moments(p, x, y, cap + 1, pair) == cl::invalid_value);
  auto near = [](T a, T b) { require_true(__builtin_fabs(a - b) < (sizeof(T) == 4 ? 1e-4 : 1e-11) * (1 + __builtin_fabs(b))); };
  for ( usize mode = 0; mode < 5; ++mode ) {
    usize n = mode == 0 ? cap : mode == 1 ? 1 : mode == 2 ? W - 1 : mode == 3 ? W + 3 : 7717;
    for ( usize j = 0; j < n; ++j ) {
      u[j] = mode == 4 ? T(1048576) + sample() / 8 : mode == 3 ? sample() * T(1e30) : mode == 2 ? 0 : sample() / 8;
      v[j] = sample() + u[j] / 4;
    }
    check(x.write(dev, u.data(), n));
    check(y.write(dev, v.data(), n));
    {
      i32 status = s::gpu::central_moments(p, x, n, r);
      if ( status ) {
        char log[8192]{};
        if ( !p.build_log(log, sizeof(log)) ) sb::print(log);
      }
      check(status);
    }
    check(s::gpu::moments(p, x, y, n, pair));
    auto wanted = s::central_moments(u.data(), u.data() + n);
    auto cmp = s::moments(u.data(), u.data() + n, v.data(), v.data() + n);
    require_true(r.count == n && r.exponent == wanted.exponent);
    near(r.absolute, wanted.absolute);
    near(r.second, wanted.second);
    near(r.third, wanted.third);
    near(r.fourth, wanted.fourth);
    near(r.standard_deviation(), wanted.standard_deviation());
    require_true(pair.count == n && pair.x_exponent == cmp.x_exponent && pair.y_exponent == cmp.y_exponent);
    near(pair.xx, cmp.xx);
    near(pair.yy, cmp.yy);
    near(pair.xy, cmp.xy);
    near(pair.x_origin, cmp.x_origin);
    near(pair.x_offset, cmp.x_offset);
    near(pair.y_origin, cmp.y_origin);
    near(pair.y_offset, cmp.y_offset);
    if ( pair.xx && pair.yy ) near(pair.correlation(), cmp.correlation());
    if ( mode != 3 ) {
      near(r.variance(), wanted.variance());
      near(pair.covariance(), cmp.covariance());
    }
    constexpr usize sizes[] = { 1, 17, 1024, 1055 };
    for ( usize bins : sizes ) {
      check(s::gpu::histogram(p, x, n, -10, 10, out, bins));
      check(out.read(dev, counts.data(), bins));
      for ( usize j = 0; j < bins; ++j ) expected[j] = 0;
      for ( usize j = 0; j < n; ++j )
        if ( u[j] >= -10 && u[j] < 10 ) ++expected[usize((u[j] + 10) * 8) * bins / 160];
      for ( usize j = 0; j < bins; ++j ) require_true(counts[j] == expected[j]);
    }
  }
  // NOTE: cancel after combining lanes or partial blocks or more than one block per lane
  constexpr usize length = 8 * W * W;
  static_assert(length <= cap);
  constexpr usize positions[][4] = { { 0, 1, 2, 3 }, { 0, W, 2 * W, 3 * W }, { 0, W, 1, W + 1 }, { 0, W, W * W, W * W + W } };
  constexpr T large = sizeof(T) == 4 ? T(0x1p30) : T(0x1p60);
  for ( auto &idx : positions ) {
    const usize n = idx[1] == 1 ? 4 : length;
    for ( usize i = 0; i < n; ++i ) u[i] = v[i] = 0;
    u[idx[0]] = large;
    u[idx[1]] = -large;
    u[idx[2]] = 1;
    u[idx[3]] = -1;
    v[idx[0]] = v[idx[1]] = v[idx[2]] = 1;
    v[idx[3]] = -3;
    check(x.write(dev, u.data(), n));
    check(y.write(dev, v.data(), n));
    check(s::gpu::moments(p, x, y, n, pair));
    require_true(pair.covariance() == T(4) / n);
    u[idx[3]] = 0;
    check(x.write(dev, u.data(), n));
    check(s::gpu::moments(p, x, x, n, pair));
    require_true(pair.x_offset == T(1) / large / n && pair.y_offset == pair.x_offset);
  }
  T balanced[] = { large, -large, 1, 1, -2 };
  check(x.write(dev, balanced, 5));
  check(s::gpu::central_moments(p, x, 5, r));
  require_true(r.third == T(-6) / large / large / large);
  constexpr T step = sizeof(T) == 4 ? T(0x1p-18) : T(0x1p-47);
  T edge[] = { T(53) - step, 53, T(53) + step, 100, -1 };
  check(x.write(dev, edge, 5));
  check(s::gpu::histogram(p, x, 5, 0, 100, out, 100));
  check(out.read(dev, counts.data(), 100));
  for ( usize j = 0; j < 100; ++j ) require_true(counts[j] == (j == 52 ? 1u : j == 53 ? 2u : 0u));
  constexpr T high = micron::numeric_limits<T>::max();
  T extreme[] = { -high, -1, 0, 1, high };
  check(x.write(dev, extreme, 5));
  check(s::gpu::histogram(p, x, 5, -high, high, out, 2));
  check(out.read(dev, counts.data(), 2));
  require_true(counts[0] == 2 && counts[1] == 2);

  // Both the endpoints and the differences between normal samples can
  // be subnormal. A half-open interval still excludes its right endpoint.
  using U = micron::conditional_t<sizeof(T) == 4, u32, u64>;
  constexpr T tiny = __builtin_bit_cast(T, U(1)), low = sizeof(T) == 4 ? T(0x1p-126f) : T(0x1p-1022);
  for ( T start : { -4 * tiny, low } ) {
    const T spacing = start == low ? low / 8 : tiny;
    for ( i32 i = -1; i <= 8; ++i ) u[i + 1] = start + T(i) * spacing;
    u[10] = T(__builtin_nan(""));
    check(x.write(dev, u.data(), 11));
    check(s::gpu::histogram(p, x, 11, start, start + 8 * spacing, out, 4));
    check(out.read(dev, counts.data(), 4));
    for ( usize j = 0; j < 4; ++j ) require_true(counts[j] == 2);
  }

  // With double precision the weighted significands here exceed 64 bits.
  constexpr usize bins = 8192;
  constexpr T ulp = sizeof(T) == 4 ? T(0x1p-23f) : T(0x1p-52);
  const T midpoint[] = { 1, T(1.25) - ulp, T(1.25), T(1.25) + ulp, T(1.5) - ulp, T(1.5) };
  gpu::buffer<u64> wide;
  micron::vector<u64> observed(bins);
  check(wide.allocate(dev, bins));
  check(x.write(dev, midpoint, 6));
  check(s::gpu::histogram(p, x, 6, 1, 1.5, wide, bins));
  check(wide.read(dev, observed.data(), bins));
  for ( usize j = 0; j < bins; ++j )
    require_true(observed[j] == (j == bins / 2 ? 2u : j == 0 || j == bins / 2 - 1 || j == bins - 1 ? 1u : 0u));
  gpu::buffer<T> unreadable;
  check(unreadable.allocate(dev, 1, cl::buffer_access::write_only));
  require_true(s::gpu::histogram(p, unreadable, 1, 0, 1, out, 1) == cl::invalid_operation);
  require_true(s::gpu::central_moments(p, unreadable, 1, r) == cl::invalid_operation);
  T bad[] = { T(0), T(__builtin_inf()), T(__builtin_nan("")) };
  check(y.write(dev, bad, 3));
  check(s::gpu::central_moments(p, y, 3, r));
  check(s::gpu::moments(p, x, y, 2, pair));
  require_true(!pair.count && !r.count);
  check(s::gpu::histogram(p, y, 3, 1, 1, out, 2));
  check(out.read(dev, counts.data(), 2));
  require_true(!counts[0] && !counts[1]);
  require_true(s::gpu::histogram(p, x, 1, -1, 1, out, 1057) == cl::invalid_value);
}

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("scaled centered and paired moments and real histograms");
  sweep<float, 128>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 64>(dev);
  sb::test_case("integer counts ignore negative and out of range values");
  gpu::plan<i32> p(dev);
  gpu::buffer<i32> x;
  gpu::buffer<u64> b;
  i32 values[] = { 0, 4, -1, 1, 2, 3, 3, 17, -16, 2, 0 };
  u64 out[4]{};
  check(x.allocate(dev, 11));
  check(b.allocate(dev, 4));
  check(x.write(dev, values, 11));
  check(s::gpu::bincount(p, x, 11, b, 4));
  check(b.read(dev, out, 4));
  require_true(out[0] == 2 && out[1] == 1 && out[2] == 2 && out[3] == 2);
  return 1;
}
