//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/algorithm/gpu/ordered.hpp>
#include <micron/algorithm/gpu/select.hpp>

namespace gpu = micron::gpu;

namespace
{
void
bench(micron::cl::device &dev)
{
  const usize sizes[] = { 1024, 65537, 1048576 };
  gpu::workspace<u32> ws(dev);
  for ( usize n : sizes ) {
    micron::vector<u32> a(n), b(n), x(n), out(n * 2);
    for ( usize i = 0; i < n; ++i ) {
      a[i] = u32(i / 3 * 2);
      b[i] = u32(i / 5 * 3);
    }
    auto reset = [&] {
      for ( usize i = 0; i < n; ++i ) x[i] = u32(i) * 2654435761u;
    };
    constexpr auto lt = gpu::predicate::lt;
    usize count{};
    bool flag{};
    u32 value{};
    gpu_math::suite test{ dev, "u32", n, n, 1 };
    test.run("host.union", 2 * n, [&] { return gpu::set_union(ws, a, b, out, count); });
    test.run("host.intersection", 2 * n, [&] { return gpu::set_intersection(ws, a, b, out, count); });
    test.run("host.difference", 2 * n, [&] { return gpu::set_difference(ws, a, b, out, count); });
    test.run("host.symmetric", 2 * n, [&] { return gpu::set_symmetric_difference(ws, a, b, out, count); });
    test.run("host.includes", n, [&] { return gpu::includes(ws, a, b, flag); });
    test.run("host.lexical", n, [&] { return gpu::lexicographical_compare(ws, a, b, flag); });
    test.run("host.partition", n, [&] { return gpu::partition<lt>(ws, x, 1u << 31, count); }, reset);
    test.run("host.point", n, [&] { return gpu::partition_point<lt>(ws, x, 1u << 31, count); });
    test.run("host.is_partitioned", n, [&] { return gpu::is_partitioned<lt>(ws, x, 1u << 31, flag); });
    constexpr usize k = 17;
    gpu_math::suite selection{ dev, "u32", n, 1, k };
    reset();
    selection.run("host.partial_copy", n, [&] { return gpu::partial_sort_copy(ws, x, out, k); });
    selection.run("host.top_k", n, [&] { return gpu::top_k(ws, x, out, k); });
    selection.run("host.partial", n, [&] { return gpu::partial_sort(ws, x, k); }, reset);
    selection.run("host.nth", n, [&] { return gpu::nth_element(ws, x, k - 1); }, reset);
    selection.run("host.quickselect", n, [&] { return gpu::quickselect(ws, x, k - 1, value); }, reset);
  }
}
}      // namespace

int
main()
{
  return gpu_math::benchmark(bench);
}
