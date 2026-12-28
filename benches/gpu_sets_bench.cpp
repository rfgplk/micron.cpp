//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/parallel/gpu/ordered.hpp>
#include <micron/parallel/gpu/sets.hpp>

namespace gpu = micron::parallel::gpu;
using gpu_math::check;

namespace
{
void
bench(micron::cl::device &dev)
{
  gpu::plan<u32> p(dev);
  const usize sizes[] = { 63, 1024, 65537, 1048576 };
  for ( usize n : sizes ) {
    gpu::buffer<u32> a, b, ta, tb, out, tags, count;
    check(a.allocate(dev, n));
    check(b.allocate(dev, n));
    check(ta.allocate(dev, n));
    check(tb.allocate(dev, n));
    check(out.allocate(dev, n * 2));
    check(tags.allocate(dev, n * 2));
    check(count.allocate(dev, 1));
    micron::vector<u32> x(n), y(n);
    for ( usize i = 0; i < n; ++i ) {
      x[i] = u32(i);
      y[i] = u32(i) * 2654435761u;
    }
    check(ta.write(dev, x.data(), n));
    check(tb.write(dev, y.data(), n));
    const usize runs[] = { 1, 7, 4096 };
    bool flag{};
    usize length{};
    for ( usize run : runs ) {
      for ( usize i = 0; i < n; ++i ) {
        x[i] = u32(i / run * 2);
        y[i] = u32(i / run * 3);
      }
      check(a.write(dev, x.data(), n));
      check(b.write(dev, y.data(), n));
      gpu_math::suite test{ dev, "u32", n, n, run };
      test.run("merge.by_key", 2 * n, [&] { return gpu::merge_by_key(p, a, ta, b, tb, out, tags, n, n); });
      test.run("set.union", 2 * n, [&] { return gpu::set_union(p, a, b, out, n, n, count); });
      test.run("set.intersection", 2 * n, [&] { return gpu::set_intersection(p, a, b, out, n, n, count); });
      test.run("set.difference", 2 * n, [&] { return gpu::set_difference(p, a, b, out, n, n, count); });
      test.run("set.symmetric", 2 * n, [&] { return gpu::set_symmetric_difference(p, a, b, out, n, n, count); });
      test.run("set.includes", n, [&] { return gpu::includes(p, a, b, n, n, flag); });
    }
    gpu_math::suite test{ dev, "u32", n, 1, 1 };
    auto prepare = [&] {
      check(tb.copy_to(dev, out, n));
      check(dev.finish());
    };
    constexpr auto lt = gpu::predicate::lt;
    test.run("partition.stable", n, [&] { return gpu::partition<lt>(p, tb, out, n, 1u << 31, count); });
    test.run("partition.inplace", n, [&] { return gpu::partition<lt>(p, out, n, 1u << 31, length); }, prepare);
    test.run("partition.point", n, [&] { return gpu::partition_point<lt>(p, out, n, 1u << 31, count); });
    test.run("partition.point.host", n, [&] { return gpu::partition_point<lt>(p, out, n, 1u << 31, length); });
    test.run("is_partitioned.yes", n, [&] { return gpu::is_partitioned<lt>(p, out, n, 1u << 31, flag); });
    test.run("is_partitioned.no", n, [&] { return gpu::is_partitioned<lt>(p, tb, n, 1u << 31, flag); });
    test.run("lexicographical_compare.early", n, [&] { return gpu::lexicographical_compare(p, ta, tb, n, n, flag); });
    check(ta.copy_to(dev, out, n));
    check(dev.finish());
    test.run("lexicographical_compare.equal", n, [&] { return gpu::lexicographical_compare(p, ta, out, n, n, flag); });
    test.run("set.union.skew", n + 1, [&] { return gpu::set_union(p, ta, b, out, n, 1, length); });
  }
}
}      // namespace

int
main()
{
  return gpu_math::benchmark(bench);
}
