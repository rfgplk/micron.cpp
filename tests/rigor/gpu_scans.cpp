//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/parallel/gpu/scans.hpp>

namespace
{
template<class T, usize W>
void
sweep(cl::device &dev)
{
  constexpr usize tile = 4 * W, cap = W == 2 ? 4099 : tile * tile + tile + 9;
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> in, out;
  gpu::buffer<u32> flags, empty;
  micron::vector<T> x(cap), got(cap + 1);
  micron::vector<u32> heads(cap, 0);
  u32 state = 183191;
  for ( usize i = 0; i < cap; ++i ) {
    state = 1664525u * state + 1013904223u;
    x[i] = T((state >> 16) % 7);
    heads[i] = (i % (3 * tile + 1) == 0 || i == tile - 1 || i == tile || i == tile + 1 || state % 997 == 0) ? 13 : 0;
  }
  heads[0] = 0;
  check(in.allocate(dev, cap));
  check(out.allocate(dev, cap + 1));
  check(flags.allocate(dev, cap));
  check(in.write(dev, x.data(), cap));
  check(flags.write(dev, heads.data(), cap));
  check(dev.fill(out.storage(), T(99), (cap + 1) * sizeof(T)));
  const auto before = dev.stats();
  require_true(gpu::segmented_exclusive_scan(p, in, empty, out, cap) == cl::invalid_value);
  require_true(gpu::segmented_inclusive_scan(p, in, flags, out, cap + 1) == cl::invalid_value);
  require_true(gpu::inclusive_scan<"a+b">(p, in, out, cap + 1, 0) == cl::invalid_value);
  if constexpr ( micron::is_same_v<T, u32> ) require_true(gpu::segmented_inclusive_scan(p, in, flags, flags, cap) == cl::copy_overlap);
  require_true(before.dispatches == dev.stats().dispatches);
  const usize sizes[]
      = { 0,  1, 2, 3, 4, 5, W - 1, tile - 1, tile, tile + 1, 2 * tile, 2 * tile + 3, 8 * tile, 8 * tile + 1, tile * tile, tile * tile + 1,
          cap };
  for ( usize n : sizes ) {
    auto test = [&](auto &buf, auto invoke, bool segmented, bool exclusive, T init, auto op) {
      if ( &buf == &in )
        check(in.write(dev, x.data(), cap));
      else
        check(dev.fill(buf.storage(), T(99), (cap + 1) * sizeof(T)));
      auto now = dev.stats();
      check(invoke());
      require_true(dev.stats().blocking_calls == now.blocking_calls && dev.stats().downloaded_bytes == now.downloaded_bytes);
      if ( n || &buf == &out ) check(buf.read(dev, got.data(), n + (&buf == &out)));
      T acc = init;
      for ( usize i = 0; i < n; ++i ) {
        if ( segmented && heads[i] ) acc = init;
        T value = op(acc, x[i]);
        if ( got[i] != (exclusive ? acc : value) ) {
          sb::print("prefix mismatch at ", i, " length ", n, " width ", W);
          require_true(false);
        }
        acc = value;
      }
      if ( &buf == &out ) require_true(got[n] == 99);
    };
    auto add = [](T a, T b) { return T(a + b); };
    auto maximum = [](T a, T b) { return a > b ? a : b; };
    auto first = [](T a, T b) { return a ? a : b; };
    check(in.write(dev, x.data(), cap));
    test(out, [&] { return gpu::inclusive_scan<"max(a,b)">(p, in, out, n, 2); }, false, false, 2, maximum);
    test(out, [&] { return gpu::exclusive_scan<"a+b">(p, in, out, n, 7); }, false, true, 7, add);
    test(out, [&] { return gpu::segmented_inclusive_scan(p, in, flags, out, n, 13); }, true, false, 13, add);
    test(out, [&] { return gpu::segmented_exclusive_scan<"a!=0?a:b">(p, in, flags, out, n, 0); }, true, true, 0, first);
    test(in, [&] { return gpu::exclusive_scan<"max(a,b)">(p, in, in, n, 1); }, false, true, 1, maximum);
    test(in, [&] { return gpu::segmented_exclusive_scan(p, in, flags, in, n, 9); }, true, true, 9, add);
  }
  check(in.write(dev, x.data(), cap));
  check(dev.fill(flags.storage(), 0u, cap * sizeof(u32)));
  check(gpu::segmented_inclusive_scan(p, in, flags, out, cap, 3));
  check(out.read(dev, got.data(), cap));
  T sum = 3;
  for ( usize i = 0; i < cap; ++i ) {
    sum += x[i];
    require_true(got[i] == sum);
  }
  check(dev.fill(flags.storage(), 1u, cap * sizeof(u32)));
  check(gpu::segmented_inclusive_scan(p, in, flags, in, cap, 5));
  check(in.read(dev, got.data(), cap));
  for ( usize i = 0; i < cap; ++i ) require_true(got[i] == x[i] + 5);
}
}      // namespace

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("custom and segmented prefixes across recursive boundaries");
  sweep<u32, 128>(dev);
  sweep<i64, 2>(dev);
  sweep<float, 32>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 64>(dev);
  sb::end_test_case();
  return 1;
}
