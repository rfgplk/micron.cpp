//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/parallel/gpu/elementwise.hpp>
#include <micron/parallel/gpu/reduce.hpp>
namespace gpu = micron::parallel::gpu;
using gpu_math::check;

namespace
{
void
bench(micron::cl::device &dev)
{
  gpu::plan<float> p(dev);
  const usize sizes[] = { 1024, 65537, 1048576, 8388608 };
  for ( usize n : sizes ) {
    gpu_math::suite test{ dev, "f32", n, 1, 1 };
    gpu::buffer<float> x, y, z, out;
    check(x.allocate(dev, n));
    check(y.allocate(dev, n));
    check(z.allocate(dev, n));
    check(out.allocate(dev, 1));
    check(dev.fill(x.storage(), 0.5f, n * sizeof(float)));
    check(dev.fill(y.storage(), 0.25f, n * sizeof(float)));
    float got{};
    test.run("reduce.sum", n, [&] { return gpu::reduce<"a+b">(p, x, n, 0, got); });
    test.run("reduce.max.resident", n, [&] { return gpu::reduce<"max(a,b)">(p, x, n, 0, out); });
    test.run("reduce.square", 2 * n, [&] { return gpu::transform_reduce<"x*x">(p, x, n, 0, got); });
    test.run("reduce.square.resident", 2 * n, [&] { return gpu::transform_reduce<"x*x">(p, x, n, 0, out); });
    test.run("reduce.square.split", 2 * n, [&] {
      if ( i32 e = gpu::transform<"x*x">(p, x, z, n) ) return e;
      return gpu::reduce<"a+b">(p, z, n, 0, out);
    });
    test.run("reduce.dot", 2 * n, [&] { return gpu::transform_reduce<"x*y">(p, x, y, n, 0, got); });
    test.run("reduce.dot.resident", 2 * n, [&] { return gpu::transform_reduce<"x*y">(p, x, y, n, 0, out); });
    test.run("reduce.dot.reference", 2 * n, [&] { return gpu::inner_product(p, x, y, n, 0, got); });
  }
}
}      // namespace

int
main()
{
  return gpu_math::benchmark(bench);
}
