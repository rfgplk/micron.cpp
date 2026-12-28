//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu_sort.hpp"
#include <micron/algorithm/gpu/ordered.hpp>
#include <micron/algorithm/ordered.hpp>

namespace
{
using namespace gpu_sort_reference;

template<class T, usize W>
void
sweep(cl::device &dev)
{
  constexpr usize cap = 4 * W * (W + 11) + 7;
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> data;
  gpu::buffer<u32> flag, empty;
  micron::vector<T> input(cap), out(cap);
  check(data.allocate(dev, cap));
  check(flag.allocate(dev, 1));
  bool advanced = true;
  auto before = dev.stats();
  require_true(gpu::next_permutation(p, data, cap + 1, advanced) == cl::invalid_value);
  require_true(gpu::prev_permutation(p, data, cap, empty) == cl::invalid_value);
  if constexpr ( micron::is_same_v<T, u32> ) require_true(gpu::next_permutation(p, data, cap, data) == cl::copy_overlap);
  require_true(advanced && before.dispatches == dev.stats().dispatches);

  auto verify = [&](usize n, bool previous) {
    input[n] = T(91);
    check(data.write(dev, input.data(), n + 1));
    const auto stats = dev.stats();
    if ( previous )
      check(gpu::prev_permutation(p, data, n, flag));
    else
      check(gpu::next_permutation(p, data, n, flag));
    require_true(dev.stats().blocking_calls == stats.blocking_calls);
    const bool expected = previous ? micron::prev_permutation(input.data(), input.data() + n, less<T>)
                                   : micron::next_permutation(input.data(), input.data() + n, less<T>);
    u32 value{};
    check(flag.read(dev, &value, 1));
    require_true(value == u32(expected));
    check(data.read(dev, out.data(), n + 1));
    compare(out.data(), input.data(), n + 1);
    if ( previous )
      check(gpu::next_permutation(p, data, n, advanced));
    else
      check(gpu::prev_permutation(p, data, n, advanced));
    const bool back = previous ? micron::next_permutation(input.data(), input.data() + n, less<T>)
                               : micron::prev_permutation(input.data(), input.data() + n, less<T>);
    require_true(advanced == back);
    check(data.read(dev, out.data(), n + 1));
    compare(out.data(), input.data(), n + 1);
  };

  const usize sizes[] = { 0, 1, 2, 3, W - 1, W, W + 1, 4 * W + 1, 32 * W - 1, 32 * W, 32 * W + 1, 32 * W + 2, 32 * W + 3, cap - 1 };
  for ( usize n : sizes ) {
    for ( usize i = 0; i < n; ++i ) input[i] = sample<T>(i);
    verify(n, false);
    verify(n, true);
    for ( usize i = 0; i < n; ++i ) input[i] = T(i / 3);
    verify(n, true);
    if ( n > 1 ) input[0] = T(n);
    verify(n, true);
    for ( usize i = 0; i < n; ++i ) input[i] = T((n - i) / 3);
    verify(n, false);
    if ( n > 1 ) input[0] = T(0);
    verify(n, false);
    for ( usize i = 0; i < n; ++i ) input[i] = T(4);
    verify(n, false);
  }
  for ( usize extra = 2; extra <= 3; ++extra ) {
    const usize n = 32 * W + extra;
    for ( usize i = 0; i < n; ++i ) input[i] = T(i >= n - 3);
    check(p.reserve(16 * sizeof(u32)));
    check(dev.fill(p.scratch(), 0x55555555u, 16 * sizeof(u32)));
    verify(n, false);
  }
  for ( usize pos = 4 * W - 2; pos <= 4 * W + 2; ++pos ) {
    for ( usize i = 0; i < cap - 1; ++i ) input[i] = T(i <= pos ? 0 : 1);
    verify(cap - 1, false);
  }
}

void
host(cl::device &dev)
{
  micron::gpu::workspace<i32> ws(dev);
  micron::vector<i32> values{ -1, 0, 0, 1 }, original(values), empty;
  bool advanced = true;
  check(micron::gpu::next_permutation(ws, empty, advanced));
  require_true(!advanced);
  usize count{};
  do {
    check(micron::gpu::next_permutation(ws, values, advanced));
    ++count;
  } while ( advanced && count <= 12 );
  require_true(!advanced && count == 12);
  compare(values.data(), original.data(), 4);
  check(micron::gpu::prev_permutation(ws, values, advanced));
  require_true(!advanced && values[0] == 1 && values[3] == -1);
}
}      // namespace

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("permutations with repeated keys and multi group suffixes");
  sweep<u32, 128>(dev);
  sweep<i64, 2>(dev);
  sweep<float, 32>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 64>(dev);
  host(dev);
  sb::end_test_case();
  return 1;
}
