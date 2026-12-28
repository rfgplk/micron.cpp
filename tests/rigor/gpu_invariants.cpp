//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/parallel/gpu/ordered.hpp>
#include <micron/parallel/gpu/scans.hpp>
#include <micron/parallel/gpu/sort.hpp>

namespace
{
template<usize W>
void
boundaries(cl::device &dev)
{
  constexpr cl::compute_range grid{ 1, { W }, { W } };
  if ( !grid.valid(dev.info().limits) ) return;
  constexpr usize cap = 64 * W + 2;
  constexpr usize sizes[] = { 0,     1,         W - 1,      W,      W + 1,      4 * W - 1,  4 * W,  4 * W + 1, 8 * W - 1,
                              8 * W, 8 * W + 1, 32 * W - 1, 32 * W, 32 * W + 1, 64 * W - 1, 64 * W, 64 * W + 1 };
  constexpr usize keys = 19;
  constexpr float nan = __builtin_nanf("");
  constexpr float guard = -191;
  gpu::plan<float, W> p(dev);
  gpu::buffer<float> values, queries, scanned;
  gpu::buffer<u32> first, last, flags;
  check(values.allocate(dev, cap));
  check(queries.allocate(dev, keys, cl::buffer_access::read_only));
  check(first.allocate(dev, keys, cl::buffer_access::write_only));
  check(last.allocate(dev, keys, cl::buffer_access::write_only));
  check(flags.allocate(dev, cap, cl::buffer_access::read_only));
  check(scanned.allocate(dev, cap, cl::buffer_access::write_only));
  micron::vector<float> input(cap), result(cap);
  micron::vector<u32> heads(cap);
  float q[keys]{};
  for ( usize j = 0; j < keys - 1; ++j ) q[j] = float(j);
  q[keys - 1] = nan;
  check(queries.write(dev, q, keys));
  for ( usize n : sizes ) {
    u32 bins[keys]{};
    for ( usize i = 0; i < n; ++i ) {
      const u32 value = (i * 117 + (i >> 2)) % 17;
      ++bins[value];
      input[i] = float(value);
      heads[i] = (i + 1) % (4 * W + 1) == 0 || (i % (8 * W) == 0 && i < 32 * W);
    }
    input[n] = guard;
    check(values.write(dev, input.data(), n + 1));
    if ( n ) check(flags.write(dev, heads.data(), n));
    check(dev.fill(scanned.storage(), guard, (n + 1) * sizeof(float)));
    check(gpu::segmented_inclusive_scan<gpu::binary_op::add>(p, values, flags, scanned, n, 3));
    check(scanned.read(dev, result.data(), n + 1));
    float prefix = 3;
    for ( usize i = 0; i < n; ++i ) {
      if ( heads[i] ) prefix = 3;
      prefix += input[i];
      require_true(prefix == result[i]);
    }
    require_true(result[n] == guard);

    bool sorted{};
    if ( n > 1 ) {
      --bins[0];
      ++bins[keys - 1];
      check(values.write(dev, &nan, 1));
      check(gpu::is_sorted(p, values, n, sorted));
      require_true(!sorted);
    }
    check(gpu::stable(p, values, n));
    check(gpu::is_sorted(p, values, n, sorted));
    require_true(sorted);
    check(gpu::equal_range(p, values, queries, first, last, n, keys));
    check(values.read(dev, result.data(), n + 1));
    u32 lo[keys]{}, hi[keys]{}, pos{};
    check(first.read(dev, lo, keys));
    check(last.read(dev, hi, keys));
    for ( usize j = 0; j < keys; ++j ) {
      require_true(lo[j] == pos && hi[j] == pos + bins[j]);
      for ( usize k = 0; k < bins[j]; ++k, ++pos ) require_true(j == keys - 1 ? __builtin_isnan(result[pos]) : result[pos] == q[j]);
    }
    require_true(pos == n && result[n] == guard);
  }
}
}      // namespace

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("segmented prefixes stable order and equal ranges at every supported width");
  boundaries<2>(dev);
  boundaries<4>(dev);
  boundaries<8>(dev);
  boundaries<16>(dev);
  boundaries<32>(dev);
  boundaries<64>(dev);
  boundaries<128>(dev);
  boundaries<256>(dev);
  sb::end_test_case();
  return 1;
}
