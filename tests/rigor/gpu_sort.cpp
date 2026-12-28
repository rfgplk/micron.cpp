//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu_sort.hpp"
#include <micron/parallel/gpu/sort.hpp>

namespace
{
using namespace gpu_sort_reference;

template<class T, usize W>
void
sweep(cl::device &dev)
{
  constexpr usize tile = W * 4, capacity = 128 * tile + 39;
  micron::vector<T> host(capacity), tmp(capacity), runs(capacity);
  gpu::buffer<T> a, b, out;
  gpu::plan<T, W> p(dev);
  check(gpu::sort(p, a, 0));
  check(gpu::merge(p, a, b, out, 0, 0));
  require_true(gpu::sort(p, a, 1) != 0);
  check(a.allocate(dev, capacity));
  check(b.allocate(dev, capacity));
  check(out.allocate(dev, capacity));

  const auto before = dev.stats();
  require_true(gpu::sort(p, a, capacity + 1) != 0);
  require_true(gpu::merge(p, a, b, out, capacity, 1) != 0);
  require_true(gpu::merge(p, a, b, a, 1, 1) == cl::copy_overlap);
  require_true(gpu::merge(p, a, b, b, 1, 1) == cl::copy_overlap);
  require_true(gpu::merge(p, a, b, out, micron::numeric_limits<usize>::max(), 1) != 0);
  require_true(dev.stats().dispatches == before.dispatches && dev.stats().allocations == before.allocations);
  const usize sizes[]
      = { 1,           2, 3, 4, 5, W - 1, W, W + 1, tile - 1, tile, tile + 1, 2 * tile - 1, 2 * tile, 2 * tile + 1, 3 * tile, 8 * tile + 3,
          capacity - 1 };
  for ( usize n : sizes ) {
    for ( usize i = 0; i < n; ++i ) host[i] = sample<T>(i);
    host[n] = static_cast<T>(37);
    check(a.write(dev, host.data(), n + 1));
    const auto start = dev.stats();
    check(gpu::stable(p, a, n));
    require_true(dev.stats().uploaded_bytes == start.uploaded_bytes && dev.stats().downloaded_bytes == start.downloaded_bytes);
    require_true(dev.stats().blocking_calls == start.blocking_calls && dev.stats().copied_bytes == start.copied_bytes);
    require_true((dev.stats().dispatches != start.dispatches) == (n > 1));
    if ( n <= tile ) require_true(dev.stats().allocations == start.allocations);
    reference(host.data(), tmp.data(), n);
    check(a.read(dev, tmp.data(), n + 1));
    compare(tmp.data(), host.data(), n + 1);
  }

  const auto allocations = dev.stats().allocations;
  for ( usize k = 0; k < 32; ++k ) {
    const usize n = 2 + random_word() % (8 * tile), m = k < 2 ? k * n : random_word() % n;
    for ( usize i = 0; i < n; ++i ) {
      if ( k == 2 )
        host[i] = static_cast<T>(n - i);
      else if ( k == 3 )
        host[i] = static_cast<T>(19);
      else
        host[i] = sample<T>(i);
    }
    check(a.write(dev, host.data(), n));
    check(gpu::merge(p, a, n));
    check(a.read(dev, tmp.data(), n));
    reference(host.data(), runs.data(), n);
    compare(tmp.data(), host.data(), n);

    // NOTE: reconstruct the input in two sorted runs with interleaved keys
    usize left = 0, right = m;
    for ( usize i = 0; i < n; ++i ) {
      const bool choose_left = left < m && (right == n || (random_word() & 1));
      runs[choose_left ? left++ : right++] = host[i];
    }
    if ( m ) check(a.write(dev, runs.data(), m));
    if ( m < n ) check(b.write(dev, runs.data() + m, n - m));
    runs[n] = T(53);
    check(out.write(dev, runs.data() + n, 1, n));
    check(gpu::merge(p, a, b, out, m, n - m));
    reference(runs.data(), tmp.data(), n);
    check(out.read(dev, tmp.data(), n + 1));
    compare(tmp.data(), runs.data(), n + 1);
  }
  require_true(dev.stats().allocations == allocations);

  for ( usize i = 0; i < tile; ++i ) {
    host[i] = static_cast<T>(i);
    host[tile + i] = host[i];
  }
  check(a.write(dev, host.data(), tile));
  check(gpu::merge(p, a, a, out, tile, tile));
  reference(host.data(), tmp.data(), 2 * tile);
  check(out.read(dev, tmp.data(), 2 * tile));
  compare(tmp.data(), host.data(), 2 * tile);
}
}      // namespace

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("stable tile sort and merge path across group boundaries");
  sweep<i32, 2>(dev);
  sweep<u32, 128>(dev);
  sweep<i64, 64>(dev);
  sweep<u64, 256>(dev);
  sweep<float, 128>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 128>(dev);
  sb::end_test_case();
  return 1;
}
