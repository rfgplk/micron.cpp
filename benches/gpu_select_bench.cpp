//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/parallel/gpu/select.hpp>

namespace gpu = micron::parallel::gpu;
using gpu_math::check;

namespace
{
template<class T>
void
bench(micron::cl::device &dev, const char *name)
{
  gpu::plan<T> p(dev);
  const usize sizes[] = { 257, 1024, 65537, 1048576 };
  for ( usize n : sizes ) {
    gpu::buffer<T> data, out;
    check(data.allocate(dev, n));
    check(out.allocate(dev, n));
    micron::vector<T> input(n);
    for ( usize i = 0; i < n; ++i ) input[i] = T((u32(i) * 2654435761u) % (n / 3));
    check(data.write(dev, input.data(), n));
    auto reset = [&] {
      check(data.copy_to(dev, out, n));
      check(dev.finish());
    };
    gpu_math::suite full{ dev, name, n, 1, n };
    full.run("select.full_sort", n, [&] { return gpu::sort(p, out, n); }, reset);
    const usize sizes_k[] = { 1, 17, n / 8, n / 2, n };
    for ( usize k : sizes_k ) {
      T result{};
      gpu_math::suite test{ dev, name, n, 1, k };
      test.run("select.partial_copy", n, [&] { return gpu::partial_sort_copy(p, data, out, n, k); });
      test.run("select.top_k", n, [&] { return gpu::top_k(p, data, out, n, k); });
      test.run("select.partial", n, [&] { return gpu::partial_sort(p, out, n, k); }, reset);
      test.run("select.nth", n, [&] { return gpu::nth_element(p, out, n, k - 1); }, reset);
      test.run("select.quickselect", n, [&] { return gpu::quickselect(p, out, n, k - 1, result); }, reset);
    }
  }
}
}      // namespace

int
main()
{
  return gpu_math::benchmark([](micron::cl::device &dev) {
    bench<u32>(dev, "u32");
    bench<float>(dev, "float");
  });
}
