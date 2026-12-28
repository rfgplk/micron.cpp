//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/math/statistics/gpu/statistics.hpp>
namespace s = micron::math::statistics;

int
main()
{
  return gpu_math::benchmark([](micron::cl::device &dev) {
    s::gpu::plan<float> p(dev);
    s::gpu::plan<i32> ip(dev);
    constexpr usize sizes[] = { 4096, 1048576, 8388608 };
    for ( usize n : sizes ) {
      gpu_math::suite bench{ dev, "f32", n, 1, 0 };
      s::gpu::buffer<float> x, y;
      s::gpu::buffer<i32> z;
      s::gpu::buffer<u64> c;
      gpu_math::check(x.allocate(dev, n));
      gpu_math::check(y.allocate(dev, n));
      gpu_math::check(z.allocate(dev, n));
      gpu_math::check(c.allocate(dev, 4096));
      micron::vector<float> v(n);
      micron::vector<i32> u(n);
      for ( usize i = 0; i < n; ++i ) {
        u[i] = i32(i % 256);
        v[i] = float(u[i] - 128) / 16;
      }
      gpu_math::check(x.write(dev, v.data(), n));
      gpu_math::check(y.write(dev, v.data(), n));
      gpu_math::check(z.write(dev, u.data(), n));
      s::sample_moments<float> r;
      s::paired_moments<float> pair;
      bench.run("central_moments", n, [&] { return s::gpu::central_moments(p, x, n, r); });
      bench.run("moments", n, [&] { return s::gpu::moments(p, x, y, n, pair); });
      constexpr usize sizes_bins[] = { 16, 256, 4096 };
      for ( usize bins : sizes_bins ) {
        bench.n = bins;
        bench.run("histogram", n, [&] { return s::gpu::histogram(p, x, n, -8, 8, c, bins); });
        gpu_math::suite{ dev, "i32", n, bins, 0 }.run("bincount", n, [&] { return s::gpu::bincount(ip, z, n, c, bins); });
      }
    }
  });
}
