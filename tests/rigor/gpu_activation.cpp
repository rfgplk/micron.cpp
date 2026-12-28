//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/activation.hpp>
#include <micron/math/activation/gpu/activation.hpp>

namespace a = micron::math::activation;

template<class T, usize W>
void
sweep(cl::device &dev)
{
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> x, y, b;
  constexpr usize cols = 67, n = cols * 31;
  micron::vector<T> host(n + 1), result(n + 1);
  u32 seed = 0x5ca7a44d;
  for ( usize i = 0; i < n; ++i ) {
    seed = 1664525u * seed + 1013904223u;
    host[i] = T(i32(seed % 20001) - 10000) / 512;
  }
  host[0] = -100;
  host[1] = 100;
  host[2] = 0;
  host[3] = -3;
  host[4] = 3;
  host[n] = 123;
  check(a::gpu::gelu(p, x, 0));
  check(x.allocate(dev, n + 1));
  check(y.allocate(dev, n + 1));
  check(b.allocate(dev, cols));
  check(b.write(dev, host.data(), cols));
  check(y.write(dev, host.data(), n + 1));
  auto run = [&](auto fn, auto oracle) {
    for ( u32 inplace = 0; inplace < 2; ++inplace ) {
      auto &out = inplace ? x : y;
      check(x.write(dev, host.data(), n + 1));
      check(fn(x, out));
      check(out.read(dev, result.data(), n + 1));
      require_true(result[n] == 123);
      for ( usize i = 0; i < n; ++i ) {
        const double ref = oracle(host[i], i);
        require_true(__builtin_fabs(result[i] - ref) < (sizeof(T) == 4 ? 3.e-6 : 1.e-12) * (1 + __builtin_fabs(ref)));
      }
    }
  };
#define TEST_ACT(name, ...)                                                                                                                \
  run(                                                                                                                                     \
      [&](auto &v, auto &w) {                                                                                                              \
        return &v == &w ? a::gpu::name(p, v, n __VA_OPT__(, ) __VA_ARGS__) : a::gpu::name(p, v, w, n __VA_OPT__(, ) __VA_ARGS__);          \
      },                                                                                                                                   \
      [](T v, usize) { return a::name(v __VA_OPT__(, ) __VA_ARGS__); })
  TEST_ACT(relu);
  TEST_ACT(leaky_relu, T(0.25));
  TEST_ACT(elu, T(0.7));
  TEST_ACT(gelu);
  TEST_ACT(gelu_approx);
  TEST_ACT(silu);
  TEST_ACT(swish, T(-0.75));
  TEST_ACT(mish);
  TEST_ACT(hard_tanh, T(-2), T(1));
  TEST_ACT(softsign);
  TEST_ACT(hardswish);
  TEST_ACT(threshold, T(0.5), T(-11));
#undef TEST_ACT
  run([&](auto &v, auto &w) { return a::gpu::sigmoid(p, v, w, n); }, [](T v, usize) { return micron::math::logistic(v); });
  run([&](auto &v, auto &w) { return a::gpu::softplus(p, v, w, n); }, [](T v, usize) { return micron::math::softplus(v); });
  run([&](auto &v, auto &w) { return a::gpu::bias_gelu(p, v, b, w, n / cols, cols); },
      [&](T v, usize i) { return a::gelu(v + host[i % cols]); });
  gpu::buffer<T> ro, wo;
  check(ro.allocate(dev, 1, cl::buffer_access::read_only));
  check(wo.allocate(dev, 1, cl::buffer_access::write_only));
  check(ro.write(dev, host.data(), 1));
  check(a::gpu::relu(p, ro, wo, 1));
  require_true(a::gpu::relu(p, wo, y, 1) == cl::invalid_operation);
  require_true(a::gpu::gelu(p, ro, 1) == cl::invalid_operation);
  require_true(a::gpu::bias_gelu(p, x, wo, y, 1, 1) == cl::invalid_operation);
  require_true(a::gpu::gelu(p, x, n + 2) == cl::invalid_value);
  require_true(a::gpu::bias_gelu(p, x, y, y, 1, 1) == cl::copy_overlap);
  require_true(a::gpu::bias_gelu(p, x, b, y, 1, cols + 1) == cl::invalid_value);
  require_true(a::gpu::bias_gelu(p, x, b, y, gpu::max_count, cols) == cl::invalid_value);
}

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("activation functions in place and out of place against micron scalar functions");
  sweep<float, 128>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 64>(dev);
  return 1;
}
