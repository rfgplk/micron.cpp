//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/integrate/gpu/samples.hpp>
#include <micron/math/integrate/samples.hpp>

namespace quad = micron::math::integrate::gpu;

template<class T, usize W>
void
exercise(cl::device &dev)
{
  sb::test_case("sampled quadrature including ragged tails reversed steps and repeated abscissae");
  constexpr usize cap = 8192 + 5;
  constexpr T dx = T(-0.25), guard = T(123);
  micron::vector<T> x(cap), y(cap), values(cap);
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> a, b, c;
  check(a.allocate(dev, cap));
  check(b.allocate(dev, cap));
  check(c.allocate(dev, cap));
  u32 state = 0xc98d2713;
  x[0] = 0;
  for ( usize i = 0; i < cap; ++i ) {
    state = state * 1664525u + 1013904223u;
    if ( i ) x[i] = x[i - 1] + T(i % 5) / T(4);
    y[i] = T((state >> 16) % 37) / T(16);
  }
  check(a.write(dev, x.data(), cap));
  const usize sizes[]
      = { 0, 1, 2, 3, 4, 5, W - 1, W, W + 1, 4 * W - 1, 4 * W, 4 * W + 1, 32 * W - 1, 32 * W, 32 * W + 1, 32 * W + 2, cap - 2 };
  for ( usize n : sizes ) {
    for ( bool regular : { false, true } )
      for ( bool simpson : { false, true } ) {
        check(b.write(dev, y.data(), cap));
        check(dev.fill(c.storage(), guard, cap * sizeof(T)));
        T result = guard;
        if ( simpson )
          check(regular ? quad::simpson(p, b, n, dx, result) : quad::simpson(p, a, b, n, result));
        else
          check(regular ? quad::trapezoid(p, b, n, dx, result) : quad::integrate_samples(p, a, b, n, result));
        if ( !simpson && !regular ) check(quad::trapezoid(p, a, b, n, result));
        const bool inplace = (n % 2) == 0;
        auto &out = inplace ? b : c;
        auto before = dev.stats();
        if ( simpson )
          check(regular ? quad::cum_simpson(p, b, out, n, dx) : quad::cum_simpson(p, a, b, out, n));
        else
          check(regular ? quad::cum_trapezoid(p, b, out, n, dx) : quad::cum_trapezoid(p, a, b, out, n));
        require_true(dev.stats().blocking_calls == before.blocking_calls);
        check(out.read(dev, values.data(), n + 1));
        require_true(values[n] == (inplace ? y[n] : guard));
        double acc = 0, even = 0;
        auto verify = [&](T v) {
          double err = double(v) - acc;
          double scale = (acc < 0 ? -acc : acc) + 1;
          double tol = scale * (sizeof(T) == 4 ? 0.00002 : 1e-11);
          require_true(err >= -tol && err <= tol);
        };
        for ( usize i = 0; i < n; ++i ) {
          if ( i && simpson && !(i % 2) ) {
            double a0 = regular ? dx : x[i - 1] - x[i - 2], b0 = regular ? dx : x[i] - x[i - 1];
            double h = a0 + b0;
            if ( a0 && b0 ) even += h / 6 * ((2 - b0 / a0) * y[i - 2] + h * h / (a0 * b0) * y[i - 1] + (2 - a0 / b0) * y[i]);
            acc = even;
          } else if ( i )
            acc += (regular ? dx : x[i] - x[i - 1]) * (y[i] + y[i - 1]) * 0.5;
          verify(values[i]);
        }
        verify(result);
      }
  }
  // Overwrite the abscissae after all work groups have read them. Every
  // prefix, including the first one in each group, must integrate exactly.
  constexpr usize count = 32 * W + 1;
  for ( usize i = 0; i < count; ++i ) x[i] = T(i + 8);
  x[count] = guard;
  check(a.write(dev, x.data(), count + 1));
  check(dev.fill(b.storage(), T(1), count * sizeof(T)));
  check(quad::cum_trapezoid(p, a, b, a, count));
  check(a.read(dev, values.data(), count + 1));
  for ( usize i = 0; i < count; ++i ) require_true(values[i] == T(i));
  require_true(values[count] == guard);
  T result{};
  require_true(quad::cum_simpson(p, a, b, c, cap + 1) == cl::invalid_value);
  require_true(quad::trapezoid(p, b, cap + 1, dx, result) == cl::invalid_value);
  constexpr T high = T(sizeof(T) == 4 ? 0x1p127 : 0x1p1023);
  constexpr T span = T(sizeof(T) == 4 ? 0x1p70 : 0x1p600);
  for ( T step : { T(0.5), T(-0.5) } ) {
    check(dev.fill(b.storage(), high, 3 * sizeof(T)));
    check(quad::trapezoid(p, b, 2, step, result));
    require_true(result == step * high);
    check(quad::cum_trapezoid(p, b, c, 2, step));
    check(c.read(dev, values.data(), 2));
    require_true(values[1] == result);
    check(quad::simpson(p, b, 3, step, result));
    require_true(result == step * high * 2);
    check(quad::cum_simpson(p, b, c, 3, step));
    check(c.read(dev, values.data(), 3));
    require_true(values[1] == step * high && values[2] == result);
  }
  for ( T h : { span, -span, 1 / span, -1 / span } ) {
    T nodes[] = { 0, h, 2 * h };
    check(a.write(dev, nodes, 3));
    check(dev.fill(b.storage(), T(1), 3 * sizeof(T)));
    check(quad::simpson(p, a, b, 3, result));
    check(quad::cum_simpson(p, a, b, c, 3));
    check(c.read(dev, values.data(), 3));
    require_true(result == 2 * h && values[2] == result && values[1] == h);
  }
  gpu::buffer<T> ro, wo;
  check(ro.allocate(dev, 3, cl::buffer_access::read_only));
  check(wo.allocate(dev, 3, cl::buffer_access::write_only));
  require_true(quad::cum_trapezoid(p, b, ro, 3, dx) == cl::invalid_operation);
  require_true(quad::simpson(p, a, wo, 3, result) == cl::invalid_operation);
  sb::end_test_case();
}

int
main()
{
  cl::device dev;
  open_device(dev);
  exercise<float, 128>(dev);
  exercise<float, 2>(dev);
  if ( dev.info().limits.fp64 ) exercise<double, 32>(dev);
  if constexpr ( !micron::is_same_v<f32, float> ) exercise<f32, 32>(dev);
  if constexpr ( !micron::is_same_v<f64, double> )
    if ( dev.info().limits.fp64 ) exercise<f64, 32>(dev);
  return 1;
}
