//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/algorithm/gpu/ordered.hpp>

namespace gpu = micron::parallel::gpu;
using gpu_math::check;

namespace
{
void
bench(micron::cl::device &dev)
{
  gpu::plan<u32> p(dev);
  micron::gpu::workspace<u32> ws(dev);
  const usize sizes[] = { 63, 1024, 65537, 1048576 };
  for ( usize n : sizes ) {
    gpu::buffer<u32> up, down, values, flag;
    check(up.allocate(dev, n));
    check(down.allocate(dev, n));
    check(values.allocate(dev, n));
    check(flag.allocate(dev, 1));
    micron::vector<u32> a(n), b(n);
    auto reset = [&] {
      for ( usize i = 0; i < n; ++i ) {
        a[i] = u32(i / 3);
        b[i] = u32((n - 1 - i) / 3);
      }
    };
    reset();
    check(up.write(dev, a.data(), n));
    check(down.write(dev, b.data(), n));
    auto ascending = [&] {
      check(up.copy_to(dev, values, n));
      check(dev.finish());
    };
    auto descending = [&] {
      check(down.copy_to(dev, values, n));
      check(dev.finish());
    };
    bool advanced{};
    gpu_math::suite test{ dev, "u32", n, 1, 1 };
    test.run("next.short", n, [&] { return gpu::next_permutation(p, values, n, flag); }, ascending);
    test.run("prev.short", n, [&] { return gpu::prev_permutation(p, values, n, flag); }, descending);
    test.run("next.wrap", n, [&] { return gpu::next_permutation(p, values, n, flag); }, descending);
    test.run("prev.wrap", n, [&] { return gpu::prev_permutation(p, values, n, advanced); }, ascending);
    test.run("host.next", n, [&] { return micron::gpu::next_permutation(ws, a, advanced); }, reset);
    test.run("host.prev", n, [&] { return micron::gpu::prev_permutation(ws, b, advanced); }, reset);
  }
}
}      // namespace

int
main()
{
  return gpu_math::benchmark(bench);
}
