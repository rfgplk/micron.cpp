//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/parallel/gpu/reduce.hpp>

namespace
{
template<class T, usize W>
void
sweep(cl::device &dev)
{
  constexpr usize tile = 4 * W, cap = W == 2 ? 4099 : tile * tile + 13;
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> a, b, out, empty;
  micron::vector<T> x(cap), y(cap);
  u32 state = 53111;
  for ( usize i = 0; i < cap; ++i ) {
    state = 1664525u * state + 1013904223u;
    x[i] = static_cast<T>((state >> 16) % 5);
    y[i] = static_cast<T>((state >> 8) % 3);
  }
  T got = 5;
  check(gpu::reduce<"a+b">(p, empty, 0, 9, got));
  require_true(got == 9);
  check(a.allocate(dev, cap));
  check(b.allocate(dev, cap));
  check(out.allocate(dev, 2));
  check(a.write(dev, x.data(), cap));
  check(b.write(dev, y.data(), cap));
  check(dev.fill(out.storage(), T(77), 2 * sizeof(T)));
  auto start = dev.stats();
  require_true(gpu::reduce<"a+b">(p, a, cap + 1, 0, got) == cl::invalid_value);
  require_true(gpu::reduce<"a+b">(p, a, 1, 0, empty) == cl::invalid_value);
  require_true(gpu::reduce<"a+b">(p, a, 1, 0, a) == cl::copy_overlap);
  require_true(gpu::transform_reduce<"x+y">(p, a, b, cap, 0, b) == cl::copy_overlap);
  require_true(gpu::transform_reduce<"x+y">(p, a, empty, cap, 0, out) == cl::invalid_value);
  require_true(dev.stats().dispatches == start.dispatches && got == 9);
  const usize sizes[]
      = { 0, 1, 2, 3, 4, 5, W + 1, tile - 1, tile, tile + 1, 2 * tile, 2 * tile + 1, 2 * tile + 3, cap - 14, cap - 13, cap };
  for ( usize n : sizes ) {
    T sum = 5, dot = 7, low = 9;
    for ( usize i = 0; i < n; ++i ) {
      sum += x[i] * x[i] + static_cast<T>(i % 2);
      dot += x[i] * y[i];
      if ( x[i] < low ) low = x[i];
    }
    start = dev.stats();
    check(gpu::transform_reduce<"x*x+(T)(i%2)">(p, a, n, 5, out));
    require_true(dev.stats().blocking_calls == start.blocking_calls && dev.stats().downloaded_bytes == start.downloaded_bytes);
    T pair[2]{};
    check(out.read(dev, pair, 2));
    require_true(pair[0] == sum && pair[1] == 77);
    check(gpu::transform_reduce<"x*y">(p, a, b, n, 7, got));
    require_true(got == dot);
    check(gpu::transform_reduce<"x*y">(p, a, b, n, 7, out));
    check(out.read(dev, &got, 1));
    require_true(got == dot);
    check(gpu::reduce<"min(a,b)">(p, a, n, 9, got));
    require_true(got == low);
    check(gpu::reduce<"b">(p, a, n, 9, out));
    check(out.read(dev, &got, 1));
    require_true(got == (n ? x[n - 1] : T(9)));
  }
  if constexpr ( micron::is_integral_v<T> && micron::is_signed_v<T> ) {
    const T ends[] = { micron::numeric_limits<T>::max(), 1, 0, 0 };
    check(a.write(dev, ends, 4));
    check(gpu::reduce<"a+b">(p, a, 4, 0, got));
    require_true(got == micron::numeric_limits<T>::min());
    check(gpu::reduce<"( b + (a) )">(p, a, 4, 0, got));
    require_true(got == micron::numeric_limits<T>::min());
    check(gpu::reduce<gpu::binary_op::add>(p, a, 4, 0, got));
    require_true(got == micron::numeric_limits<T>::min());
    check(gpu::transform_reduce<"x", gpu::binary_op::multiply>(p, a, 2, 2, got));
    require_true(got == -2);
    check(gpu::transform_reduce<"x&y", gpu::binary_op::bit_xor>(p, a, a, 2, 0, out));
    check(out.read(dev, &got, 1));
    require_true(got == (ends[0] ^ ends[1]));
    check(gpu::reduce<gpu::binary_op::bit_and>(p, a, 2, -1, got));
    require_true(got == 1);
    check(gpu::reduce<gpu::binary_op::bit_or>(p, a, 2, 0, got));
    require_true(got == ends[0]);
  }
  start = dev.stats();
  check(gpu::reduce<"a">(p, a, cap, 9, got));
  require_true(got == 9 && dev.stats().allocations == start.allocations);
}
}      // namespace

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("associative ordered folds and fused maps with resident or scalar output");
  sweep<u32, 128>(dev);
  sweep<i64, 2>(dev);
  sweep<i32, 16>(dev);
  sweep<float, 32>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 64>(dev);
  sb::end_test_case();
  return 1;
}
