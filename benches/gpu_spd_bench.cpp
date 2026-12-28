//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/math/linalg/gpu/spd.hpp>

namespace la = micron::math::linalg::gpu;

int
main()
{
  return gpu_math::benchmark([](micron::cl::device &dev) {
    using gpu_math::check;
    la::plan<float> p(dev);
    for ( usize n : { 16u, 64u, 129u, 256u, 512u } ) {
      const usize count = n * n;
      la::buffer<float> x, y, z;
      for ( auto *buf : { &x, &y, &z } ) check(buf->allocate(dev, count));
      micron::vector<float> a(count, 1.f / n);
      for ( usize i = 0; i < n; ++i ) a[i * n + i] = 2;
      check(x.write(dev, a.data(), count));
      la::view input(x, n, n), factor(y, n, n), out(z, n, n);
      gpu_math::suite bench{ dev, "f32", n, n, n };
      const u64 work = u64(n) * n * n;
      auto reset = [&] { check(z.write(dev, a.data(), count)); };
      bool spd{};
      float det{};
      bench.run("spd.chol", work / 3, [&] { return la::chol(p, input, factor, spd); });
      if ( !spd ) check(-1);
      bench.run("spd.solve", 2 * work, [&] { return la::chol_solve(p, factor, out); }, reset);
      gpu_math::suite{ dev, "f32", n, 1, n }.run("spd.solve_vector", 2 * n * n, [&] { return la::chol_solve(p, factor, z); }, reset);
      bench.run("spd.inv_sympd", 2 * work + work / 3, [&] {
        check(la::inv_sympd(p, input, factor, out, spd));
        return dev.finish();
      });
      bench.run("spd.log_det_sympd", work / 3 + 2 * n, [&] { return la::log_det_sympd(p, input, factor, det, spd); });
    }
  });
}
