//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/math/blas/gpu/mixed.hpp>
namespace bg = micron::math::blas::gpu;
namespace cg = micron::math::compute::gpu;
using gpu_math::check;

template<class A, class T>
void
sweep(micron::cl::device &dev, const char *type)
{
  cg::plan<T> p(dev);
  constexpr usize sizes[] = { 64, 257, 1024 };
  for ( usize n : sizes ) {
    gpu_math::suite bench{ dev, type, n, n, n };
    cg::buffer<A> x, y;
    cg::buffer<T> z;
    check(x.allocate(dev, n * n));
    check(y.allocate(dev, n * n));
    check(z.allocate(dev, n * n));
    micron::vector<A> u(n * n, A(1.f));
    check(x.write(dev, u.data(), n * n));
    check(y.write(dev, u.data(), n * n));
    auto a = cg::batch_view(x, 1, n, n), b = cg::batch_view(y, 1, n, n);
    auto c = cg::batch_view(z, 1, n, n);
    if constexpr ( micron::is_same_v<A, i8> ) {
      bench.run("gemm_i8", 2 * n * n * n, [&] { return bg::gemm_i8_row(p, a, b, c, 3, -8); });
      bench.run("gemm_i8_nt", 2 * n * n * n, [&] { return bg::gemm_i8_row<false, true>(p, a, b, c); });
    } else {
      bench.run("gemm_mixed", 2 * n * n * n, [&] { return bg::gemm_row(p, a, b, c); });
      bench.run("gemm_mixed_nt", 2 * n * n * n, [&] { return bg::gemm_row<false, true>(p, a, b, c); });
    }
  }
}

int
main()
{
  return gpu_math::benchmark([](micron::cl::device &dev) {
    sweep<micron::math::float16, float>(dev, "f16_f32");
    sweep<micron::math::bfloat16, float>(dev, "bf16_f32");
    sweep<i8, i32>(dev, "i8_i32");
    sweep<i8, i64>(dev, "i8_i64");
    cg::plan<float> p(dev);
    constexpr usize n = 1048576;
    cg::buffer<float> x;
    cg::buffer<i8> y;
    check(x.allocate(dev, n));
    check(y.allocate(dev, n));
    check(dev.fill(x.storage(), 0.125f, n * sizeof(float)));
    gpu_math::suite bench{ dev, "f32_i8", n, 1, 0 };
    bench.run("quantize_i8", n, [&] { return bg::quantize_i8(p, x, y, n, 0.25, 3); });
    constexpr float tiny = __builtin_bit_cast(float, u32(1));
    check(dev.fill(x.storage(), tiny, n * sizeof(float)));
    bench.run("quantize_i8.subnormal", n, [&] { return bg::quantize_i8(p, x, y, n, tiny, 9); });
  });
}
