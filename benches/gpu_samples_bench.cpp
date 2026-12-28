//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/math/integrate/gpu/samples.hpp>
#include <micron/math/integrate/samples.hpp>

namespace quad = micron::math::integrate::gpu;

void
measure(micron::cl::device &dev, usize n)
{
  using gpu_math::check;
  quad::plan<float> p(dev);
  quad::buffer<float> a, b, c;
  micron::vector<float> x(n), y(n), out(n);
  x[0] = 0;
  for ( usize i = 0; i < n; ++i ) {
    if ( i ) x[i] = x[i - 1] + float(i % 3 + 1) / 4;
    y[i] = float(i % 31) / 32;
  }
  check(a.allocate(dev, n));
  check(b.allocate(dev, n));
  check(c.allocate(dev, n));
  check(a.write(dev, x.data(), n));
  check(b.write(dev, y.data(), n));
  gpu_math::suite bench{ dev, "f32", n, 1, 1 };
  float v{};
  bench.run("cpu.integrate.simpson", 0, [&] {
    v = micron::math::integrate::simpson<float>(x.data(), y.data(), n);
    asm volatile("" : : "r"(&v) : "memory");
    return 0;
  });
  bench.run("cpu.integrate.cum_simpson", 0, [&] {
    micron::math::integrate::cum_simpson(x.data(), y.data(), out.data(), n);
    asm volatile("" : : "r"(out.data()) : "memory");
    return 0;
  });
  bench.run("integrate.trapezoid", 4 * (n - 1), [&] { return quad::trapezoid(p, a, b, n, v); });
  bench.run("integrate.trapezoid_uniform", 3 * (n - 1), [&] { return quad::trapezoid(p, b, n, 1.f, v); });
  bench.run("integrate.simpson", 0, [&] { return quad::simpson(p, a, b, n, v); });
  bench.run("integrate.simpson_uniform", 0, [&] { return quad::simpson(p, b, n, 1.f, v); });
  bench.run("integrate.cum_trapezoid", 4 * (n - 1), [&] { return quad::cum_trapezoid(p, a, b, c, n); });
  bench.run("integrate.cum_trapezoid_uniform", 3 * (n - 1), [&] { return quad::cum_trapezoid(p, b, c, n, 1.f); });
  bench.run("integrate.cum_simpson", 0, [&] { return quad::cum_simpson(p, a, b, c, n); });
  bench.run("integrate.cum_simpson_uniform", 0, [&] { return quad::cum_simpson(p, b, c, n, 1.f); });
}

int
main()
{
  return gpu_math::benchmark([](auto &dev) {
    for ( usize n : { 4096, 65537, 1048576 } ) measure(dev, n);
  });
}
