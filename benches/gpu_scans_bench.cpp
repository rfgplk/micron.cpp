//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/parallel/gpu/scans.hpp>
namespace gpu = micron::parallel::gpu;
using gpu_math::check;

namespace
{
void
bench(micron::cl::device &dev)
{
  gpu::plan<u32> p(dev);
  const usize sizes[] = { 1024, 65537, 1048576, 8388608 };
  for ( usize n : sizes ) {
    gpu::buffer<u32> x, y, heads;
    check(x.allocate(dev, n));
    check(y.allocate(dev, n));
    check(heads.allocate(dev, n));
    check(dev.fill(x.storage(), 1u, n * sizeof(u32)));
    gpu_math::suite test{ dev, "u32", n, 1, 1 };
    test.run("scan.plus.reference", n, [&] { return gpu::inclusive_scan(p, x, y, n, 5); });
    test.run("scan.plus", n, [&] { return gpu::inclusive_scan<"a+b">(p, x, y, n, 5); });
    test.run("scan.max", n, [&] { return gpu::inclusive_scan<"max(a,b)">(p, x, y, n, 0); });
    test.run("scan.exclusive.max", n, [&] { return gpu::exclusive_scan<"max(a,b)">(p, x, y, n, 0); });
    micron::vector<u32> flags(n);
    const usize spacing[] = { 17, 4099 };
    for ( usize step : spacing ) {
      for ( usize i = 0; i < n; ++i ) flags[i] = i % step == 0;
      check(heads.write(dev, flags.data(), n));
      gpu_math::suite seg{ dev, "u32", n, step, 1 };
      seg.run("scan.segmented.plus", n, [&] { return gpu::segmented_inclusive_scan(p, x, heads, y, n, 5); });
      seg.run("scan.segmented.exclusive", n, [&] { return gpu::segmented_exclusive_scan(p, x, heads, y, n, 5); });
    }
  }
}
}      // namespace

int
main()
{
  return gpu_math::benchmark(bench);
}
