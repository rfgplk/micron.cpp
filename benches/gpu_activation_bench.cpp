//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/math/activation/gpu/activation.hpp>
namespace a = micron::math::activation::gpu;

int
main()
{
  return gpu_math::benchmark([](micron::cl::device &dev) {
    a::plan<float> p(dev);
    constexpr usize sizes[] = { 4096, 1048576, 8388608 };
    for ( usize n : sizes ) {
      gpu_math::suite bench{ dev, "f32", n / 128, 128, 0 };
      a::buffer<float> x, y;
      gpu_math::check(x.allocate(dev, n));
      gpu_math::check(y.allocate(dev, n));
      micron::vector<float> host(n);
      for ( usize i = 0; i < n; ++i ) host[i] = float(i32(i % 1024) - 512) / 64;
      gpu_math::check(x.write(dev, host.data(), n));
#define BENCH_ACT(name, ...) bench.run(#name, n, [&] { return a::name(p, x, y, n __VA_OPT__(, ) __VA_ARGS__); })
      BENCH_ACT(relu);
      BENCH_ACT(leaky_relu);
      BENCH_ACT(elu);
      BENCH_ACT(gelu);
      BENCH_ACT(gelu_approx);
      BENCH_ACT(silu);
      BENCH_ACT(swish, 0.5f);
      BENCH_ACT(mish);
      BENCH_ACT(hard_tanh);
      BENCH_ACT(softsign);
      BENCH_ACT(hardswish);
      BENCH_ACT(threshold, 0, -1);
      BENCH_ACT(sigmoid);
      BENCH_ACT(softplus);
#undef BENCH_ACT
      bench.run("bias_gelu", n, [&] { return a::bias_gelu(p, x, x, y, n / 128, 128); });
    }
  });
}
