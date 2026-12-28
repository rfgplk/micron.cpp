//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/math/splines/gpu/batch.hpp>

namespace sp = micron::math::splines;
namespace sg = sp::gpu;

void
measure(micron::cl::device &dev, usize n, usize count)
{
  using gpu_math::check;
  micron::vector<float> x(n), y(n), query(count), out(count);
  for ( usize i = 0; i < n; ++i ) {
    x[i] = float(i);
    y[i] = float(i % 33) / 8;
  }
  u32 state = 0x492c56d1;
  for ( usize i = 0; i < count; ++i ) {
    state = state * 1664525 + 1013904223;
    query[i] = float((state >> 6) % (n * 16)) / 16;
  }
  micron::raw_slice<const float> xs(x.data(), n), ys(y.data(), n);
  auto near = sp::make_nearest<float>(xs, ys);
  auto line = sp::make_linear<float>(xs, ys);
  auto cubic = sp::make_cubic<float>(xs, ys);
  auto knots = sp::make_uniform_clamped_knots<float>(n, 3, 0.f, float(n - 1));
  auto basis = sp::make_bspline_from_ctrl<float>({ knots.data(), knots.size() }, ys, 3);
  gpu_math::suite bench{ dev, "f32", count, n, 1 };
  sg::spline<float> s;
  sg::plan<float> p(dev);
  sg::buffer<float> q, d;
  check(q.allocate(dev, count));
  check(d.allocate(dev, count));
  check(q.write(dev, query.data(), count));
  bench.run("cpu.splines.cubic", 0, [&] {
    sp::evaluate<float>(cubic, query.data(), out.data(), count);
    asm volatile("" : : "r"(out.data()) : "memory");
    return 0;
  });
  bench.run("cpu.splines.bspline", 0, [&] {
    for ( usize j = 0; j < count; ++j ) out[j] = sp::evaluate(basis, query[j]);
    asm volatile("" : : "r"(out.data()) : "memory");
    return 0;
  });
  auto run = [&] { return sg::evaluate(p, s, q, d, count); };
  check(s.upload(p, near));
  bench.run("splines.nearest", 0, run);
  check(s.upload(p, line));
  bench.run("splines.linear", 0, run);
  bench.run("splines.upload_cubic", 0, [&] { return s.upload(p, cubic); });
  bench.run("splines.cubic", 0, run);
  bench.run("splines.derivative", 0, [&] { return sg::derivative(p, s, q, d, count); });
  check(s.upload(p, basis));
  bench.run("splines.bspline", 0, run);
  for ( usize i = 0; i < count; ++i ) query[i] = float(i) * float(n - 1) / float(count);
  check(q.write(dev, query.data(), count));
  bench.run("splines.bspline_sorted", 0, run);
  check(s.upload(p, cubic));
  bench.run("splines.cubic_sorted", 0, run);
}

int
main()
{
  return gpu_math::benchmark([](auto &dev) {
    measure(dev, 32, 4096);
    measure(dev, 1024, 65536);
    measure(dev, 4096, 1048576);
  });
}
