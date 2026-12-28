//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/math/quants/gpu/tensors.hpp>
namespace q = micron::math::quants::gpu;

int
main()
{
  return gpu_math::benchmark([](micron::cl::device &dev) {
    q::plan<float> p(dev);
    constexpr usize sizes[] = { 8, 128, 1024, 4096 };
    for ( usize n : sizes ) {
      constexpr usize elements = 1048576;
      usize m = elements / n;
      gpu_math::suite bench{ dev, "f32", m, n, 0 };
      q::buffer<float> x, y, z;
      for ( auto *v : micron::aggregate_array<q::buffer<float> *, 3>{ { &x, &y, &z } } ) {
        gpu_math::check(v->allocate(dev, elements));
        gpu_math::check(dev.fill(v->storage(), 2.f, elements * sizeof(float)));
      }
      q::batch_view a(x, 8, m / 8, n), b(y, 8, m / 8, n), c(z, 8, m / 8, n);
#define RUN(name, ...) bench.run(#name, elements, [&] { return q::name(p, a, __VA_ARGS__); })
      RUN(add, b, c);
      RUN(subtract, b, c);
      RUN(multiply, b, c);
      RUN(divide, b, c);
      RUN(softmax, c);
      RUN(log_softmax, c);
      RUN(layer_norm, c);
      RUN(row_sum, z);
      RUN(row_mean, z);
      RUN(row_max, z);
#undef RUN
      if ( n == 4096 ) {
        constexpr usize lengths[] = { 4097, 16387, 65537, elements };
        for ( usize length : lengths ) {
          gpu_math::suite{ dev, "f32", 1, length, 0 }.run("softmax.flat", length, [&] { return q::softmax(p, x, z, length); });
        }
      }
    }
  });
}
