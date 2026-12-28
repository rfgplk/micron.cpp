//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/parallel/gpu/scan.hpp>

using gpu::predicate;

static_assert(gpu::__scan::__space<128>(512) == 0);
static_assert(gpu::__scan::__space<128>(4096) == 0);
static_assert(gpu::__scan::__space<128>(4097) == 8);
static_assert(gpu::__scan::__space<128>(4096 * 512 + 513) == 4105);

template<class T, usize W>
void
exercise(cl::device &dev)
{
  sb::test_case("seeded prefixes differences and stable compaction across work groups");
  constexpr usize tile = 4 * W;
  constexpr usize capacity = W == 2 ? 4103 : tile * tile + 7;
  constexpr T guard = 117;
  micron::vector<T> input(capacity, guard), result(capacity, guard);
  gpu::buffer<T> a, b;
  gpu::plan<T, W> p(dev);
  check(a.allocate(dev, capacity));
  check(b.allocate(dev, capacity));
  u32 state = 0x7db834cf;
  auto random = [&] { return state = state * 1664525u + 1013904223u; };

  const usize sizes[] = { 0,
                          1,
                          2,
                          3,
                          4,
                          5,
                          W - 1,
                          W,
                          W + 1,
                          tile - 1,
                          tile,
                          tile + 1,
                          2 * tile,
                          3 * tile + 3,
                          8 * tile - 1,
                          8 * tile,
                          8 * tile + 1,
                          tile * tile - 1,
                          tile * tile,
                          tile * tile + 1,
                          capacity - 3,
                          random() % (tile * tile),
                          random() % (tile * tile) };
  for ( usize n : sizes ) {
    for ( usize j = 0; j < n; ++j ) {
      T value = static_cast<T>(random() % 9);
      if constexpr ( micron::is_signed_v<T> ) value -= 4;
      if constexpr ( micron::is_floating_point_v<T> ) value *= T(0.25);
      input[j] = j && (j % tile == 0 || (random() & 4)) ? input[j - 1] : value;
    }
    input[n] = input[n + 1] = guard;
    check(a.write(dev, input.data(), n + 2));
    check(dev.fill(b.storage(), guard, (n + 2) * sizeof(T)));
    auto verify = [&](gpu::buffer<T> &dst, usize requested, auto oracle) {
      check(dst.read(dev, result.data(), requested + 1));
      for ( usize j = 0; j < requested; ++j ) {
        const T expected = oracle(j);
        if ( expected != result[j] ) {
          sb::print("length ", n, " index ", j, " actual ", result[j], " expected ", expected);
          require_true(false);
        }
      }
      require_true(result[requested] == guard);
    };

    const auto before = dev.stats();
    check(gpu::scan(p, a, b, n));
    require_true(dev.stats().blocking_calls == before.blocking_calls && dev.stats().downloaded_bytes == before.downloaded_bytes);
    T acc{};
    verify(b, n, [&](usize j) { return acc += input[j]; });
    check(gpu::inclusive_scan(p, a, b, n, 5));
    acc = 5;
    verify(b, n, [&](usize j) { return acc += input[j]; });
    check(gpu::exclusive_scan(p, a, b, n, 11));
    acc = 11;
    auto exclusive = [&](usize j) {
      T old = acc;
      if ( j < n ) acc += input[j];
      return old;
    };
    verify(b, n, exclusive);
    check(gpu::scanl(p, a, b, n, 9));
    acc = 9;
    verify(b, n + 1, exclusive);
    auto difference = [&](usize j) { return j ? input[j] - input[j - 1] : input[0]; };
    check(dev.fill(b.storage(), guard, (n + 1) * sizeof(T)));
    check(gpu::adjacent_difference(p, a, b, n));
    verify(b, n, difference);

    usize count = capacity;
    auto compact = [&](auto run, auto keep) {
      check(dev.fill(b.storage(), guard, (n + 1) * sizeof(T)));
      const auto bytes = dev.stats().downloaded_bytes;
      check(run());
      require_true(dev.stats().downloaded_bytes - bytes == (n ? sizeof(u32) : 0));
      require_true(count <= n);
      check(b.read(dev, result.data(), count + 1));
      usize k = 0;
      for ( usize j = 0; j < n; ++j )
        if ( keep(j) ) {
          require_true(k < count && result[k] == input[j]);
          ++k;
        }
      require_true(count == k && result[k] == guard);
    };
    compact([&] { return gpu::filter<predicate::gt>(p, a, b, n, 0, count); }, [&](usize j) { return input[j] > 0; });
    compact([&] { return gpu::where<predicate::le>(p, a, b, n, 1, count); }, [&](usize j) { return input[j] <= 1; });
    compact([&] { return gpu::filter<predicate::lt>(p, a, b, n, 2, count); }, [&](usize j) { return input[j] < 2; });
    compact([&] { return gpu::filter<predicate::ge>(p, a, b, n, 1, count); }, [&](usize j) { return input[j] >= 1; });
    compact([&] { return gpu::filter<predicate::eq>(p, a, b, n, 99, count); }, [](usize) { return false; });
    compact([&] { return gpu::filter<predicate::ne>(p, a, b, n, 99, count); }, [](usize) { return true; });
    compact([&] { return gpu::unique(p, a, b, n, count); }, [&](usize j) { return !j || input[j - 1] != input[j]; });

    const auto copied = dev.stats().copied_bytes;
    check(gpu::adjacent_difference(p, a, a, n));
    require_true(dev.stats().copied_bytes == copied);
    verify(a, n, difference);
    const auto allocations = dev.stats().allocations;
    check(gpu::scan(p, a, a, n));
    verify(a, n, [&](usize j) { return input[j]; });
    check(gpu::scanl(p, a, a, n, 3));
    acc = 3;
    verify(a, n + 1, exclusive);
    require_true(dev.stats().allocations == allocations);
  }
  sb::end_test_case();
}

template<class T>
void
continuity(cl::device &dev)
{
  constexpr usize cap = 4097;
  constexpr T big = sizeof(T) == 4 ? T(0x1p25) : T(0x1p54);
  gpu::plan<T, 2> p(dev);
  gpu::buffer<T> in, out;
  check(in.allocate(dev, cap + 1));
  check(out.allocate(dev, cap + 1));
  micron::vector<T> input(cap + 1, T{}), result(cap + 1);
  constexpr usize lengths[] = { 64, 65, 521, cap };
  for ( usize n : lengths ) {
    input[0] = big;
    input[8] = -big;
    input[9] = 1;
    auto verify = [&](const gpu::buffer<T> &buf, usize count, bool exclusive) {
      check(buf.read(dev, result.data(), count));
      for ( usize i = 0; i < count; ++i ) {
        const usize consumed = i + !exclusive;
        const T expected = !consumed ? T{} : consumed <= 8 ? big : consumed == 9 ? T{} : T{ 1 };
        require_true(result[i] == expected);
      }
    };
    check(in.write(dev, input.data(), n));
    check(gpu::scan(p, in, out, n));
    verify(out, n, false);
    check(gpu::exclusive_scan(p, in, out, n, 0));
    verify(out, n, true);
    check(gpu::scanl(p, in, in, n, 0));
    verify(in, n + 1, true);
  }
}

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("scan and compaction reject undersized and aliased ranges without dispatch");
  gpu::plan<u32> p(dev);
  gpu::buffer<u32> a, b;
  check(a.allocate(dev, 8));
  check(b.allocate(dev, 4));
  usize count = 42;
  require_true(gpu::scanl(p, a, b, 4, 0) == cl::invalid_value);
  require_true(gpu::scan(p, b, a, 5) == cl::invalid_value);
  require_true(gpu::exclusive_scan(p, a, b, 5, 0) == cl::invalid_value);
  require_true(gpu::adjacent_difference(p, a, b, 5) == cl::invalid_value);
  require_true(gpu::filter<predicate::ge>(p, a, a, 4, 3, count) == cl::copy_overlap);
  require_true(gpu::unique(p, a, a, 4, count) == cl::copy_overlap);
  require_true(gpu::unique(p, a, b, 5, count) == cl::invalid_value);
  require_true(count == 42 && !dev.stats().dispatches);
  sb::end_test_case();
  sb::test_case("integer prefixes and differences wrap at element width");
  gpu::plan<i32> signed_plan(dev);
  gpu::buffer<i32> values;
  check(values.allocate(dev, 5));
  const i32 src[] = { micron::numeric_limits<i32>::max(), 1, -3, micron::numeric_limits<i32>::min(), -1 };
  i32 got[5]{};
  check(values.write(dev, src, 5));
  check(gpu::scan(signed_plan, values, values, 5));
  check(values.read(dev, got, 5));
  u32 prefix{};
  for ( usize i = 0; i < 5; ++i ) {
    prefix += static_cast<u32>(src[i]);
    require_true(static_cast<u32>(got[i]) == prefix);
  }
  check(gpu::adjacent_difference(signed_plan, values, values, 5));
  check(values.read(dev, got, 5));
  for ( usize i = 0; i < 5; ++i ) require_true(got[i] == src[i]);
  sb::end_test_case();
  sb::test_case("floating tile totals preserve adjacent cancellation");
  constexpr usize n = 32 * 128 + 1;
  gpu::plan<float> fp(dev);
  gpu::buffer<float> input;
  check(input.allocate(dev, n));
  float data[n]{};
  const float limit = micron::numeric_limits<float>::max();
  data[0] = data[2] = limit;
  data[1] = data[3] = -limit;
  check(input.write(dev, data, n));
  check(gpu::scan(fp, input, input, n));
  check(input.read(dev, data, n));
  require_true(data[0] == limit && data[2] == limit && data[1] == 0);
  for ( usize i = 3; i < n; ++i ) require_true(data[i] == 0);
  sb::end_test_case();
  sb::test_case("floating cancellation survives recursive tile boundaries and seeded tails");
  continuity<float>(dev);
  if ( dev.info().limits.fp64 ) continuity<double>(dev);
  sb::end_test_case();
  exercise<u32, 128>(dev);
  exercise<i32, 2>(dev);
  exercise<i64, 32>(dev);
  exercise<u64, 16>(dev);
  exercise<float, 64>(dev);
  if ( dev.info().limits.fp64 ) exercise<double, 8>(dev);
  return 1;
}
