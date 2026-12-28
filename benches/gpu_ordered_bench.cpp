//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/parallel/gpu/ordered.hpp>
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
    gpu::buffer<u32> sorted, keys, lo, hi, total;
    check(sorted.allocate(dev, n));
    check(keys.allocate(dev, n));
    check(lo.allocate(dev, n));
    check(hi.allocate(dev, n));
    check(total.allocate(dev, 1));
    micron::vector<u32> x(n);
    for ( usize i = 0; i < n; ++i ) x[i] = i / 4 * 2;
    check(sorted.write(dev, x.data(), n));
    for ( usize i = 0; i < n; ++i ) x[i] = (static_cast<u32>(i) * 2654435761u) % (n / 2);
    check(keys.write(dev, x.data(), n));
    const usize queries[] = { 64, n };
    for ( usize m : queries ) {
      gpu_math::suite test{ dev, "u32", n, m, 1 };
      test.run("bounds.lower", m, [&] { return gpu::lower_bound(p, sorted, keys, lo, n, m); });
      test.run("bounds.upper", m, [&] { return gpu::upper_bound(p, sorted, keys, lo, n, m); });
      test.run("bounds.binary", m, [&] { return gpu::binary_search(p, sorted, keys, lo, n, m); });
      test.run("bounds.range", m, [&] { return gpu::equal_range(p, sorted, keys, lo, hi, n, m); });
      test.run("bounds.range.sorted", m, [&] { return gpu::equal_range(p, sorted, sorted, lo, hi, n, m); });
    }
    gpu_math::suite test{ dev, "u32", n, 1, 1 };
    usize count{};
    test.run("partition.resident", n, [&] { return gpu::partition_copy<gpu::predicate::lt>(p, keys, lo, hi, n, n / 4, total); });
    test.run("partition.mixed", n, [&] { return gpu::partition_copy<gpu::predicate::lt>(p, keys, lo, hi, n, n / 4, count); });
    test.run("partition.all", n, [&] { return gpu::partition_copy<gpu::predicate::lt>(p, keys, lo, hi, n, n, count); });
    test.run("partition.none", n, [&] { return gpu::partition_copy<gpu::predicate::lt>(p, keys, lo, hi, n, 0, count); });
    test.run("partition.two_filters", 2 * n, [&] {
      if ( i32 e = gpu::filter<gpu::predicate::lt>(p, keys, lo, n, n / 4, count) ) return e;
      return gpu::filter<gpu::predicate::ge>(p, keys, hi, n, n / 4, count);
    });
  }
}
}      // namespace

int
main()
{
  return gpu_math::benchmark(bench);
}
