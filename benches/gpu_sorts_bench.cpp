//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/parallel/gpu/sorts.hpp>
#include <micron/sort/radix.hpp>
namespace gpu = micron::parallel::gpu;
using gpu_math::check;

namespace
{
void
bench(micron::cl::device &dev)
{
  gpu::plan<u32> p(dev);
  const usize sizes[] = { 1024, 65537, 1048576 };
  for ( usize n : sizes ) {
    gpu::buffer<u32> src, keys, tags;
    check(src.allocate(dev, n));
    check(keys.allocate(dev, n));
    check(tags.allocate(dev, n));
    micron::vector<u32> x(n), out(n);
    const u32 bits[] = { 8, 32 };
    for ( u32 width : bits ) {
      u32 state = 0x94ac6975;
      for ( usize i = 0; i < n; ++i ) {
        state = 1664525u * state + 1013904223u;
        x[i] = state >> (32 - width);
        out[i] = static_cast<u32>(i);
      }
      check(src.write(dev, x.data(), n));
      check(tags.write(dev, out.data(), n));
      gpu_math::suite test{ dev, "u32", n, width, 1 };
      auto restore = [&] {
        check(src.copy_to(dev, keys, n));
        check(dev.finish());
      };
      test.run("sort.merge", n, [&] { return gpu::sort(p, keys, n); }, restore);
      test.run("sort.radix", n, [&] { return gpu::radix(p, keys, n); }, restore);
      test.run("sort.projected", n, [&] { return gpu::radix<"x&255">(p, keys, n); }, restore);
      test.run("sort.radix.paired", n, [&] { return gpu::radix_by_key(p, keys, tags, n); }, restore);
      test.run(
          "sort.counting", n,
          [&] {
            if ( i32 e = gpu::counting(p, keys, n) ) return e;
            return dev.finish();
          },
          restore);
      if ( width == 32 && n >= 16384 ) {
        micron::vector<u32> gap(n, 65535);
        gap[0] = 0;
        check(src.write(dev, gap.data(), n));
        test.run(
            "sort.counting.gap", n,
            [&] {
              if ( i32 e = gpu::counting(p, keys, n) ) return e;
              return dev.finish();
            },
            restore);
      }
      test.run(
          "cpu.radix", n,
          [&] {
            micron::sort::radix(out);
            asm volatile("" ::: "memory");
            return 0;
          },
          [&] { micron::copy_n(x.data(), out.data(), n); });
    }
  }
}
}      // namespace

int
main()
{
  return gpu_math::benchmark(bench);
}
