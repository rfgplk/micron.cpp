//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/parallel/gpu/elementwise.hpp>
#include <micron/parallel/gpu/memory.hpp>
#include <micron/parallel/gpu/ordered.hpp>
#include <micron/parallel/gpu/scans.hpp>
#include <micron/parallel/gpu/sort.hpp>

namespace
{
template<class T>
void
comparisons(cl::device &dev)
{
  using U = micron::conditional_t<sizeof(T) == 4, u32, u64>;
  constexpr auto bits = [](T v) { return __builtin_bit_cast(U, v); };
  constexpr T tiny = __builtin_bit_cast(T, U(1)), nan = T(__builtin_nan("1"));
  constexpr T pattern[] = { 0, tiny, -tiny, -T(0), -tiny, tiny, tiny, nan, nan };
  constexpr usize n = 9 * 8 + 1;
  gpu::plan<T, 2> p(dev);
  gpu::buffer<T> data, out, other;
  check(data.allocate(dev, n));
  check(out.allocate(dev, n + 1));
  check(other.allocate(dev, n));
  T input[n]{}, got[n + 1]{};
  for ( usize i = 0; i < n; ++i ) input[i] = pattern[i % 9];
  check(data.write(dev, input, n));
  check(gpu::fill(p, other, n, 0));
  usize pos{};
  T v{};
  check(gpu::min_at(p, data, n, pos));
  check(gpu::min(p, data, n, v));
  require_true(pos == 2 && bits(v) == bits(-tiny));
  check(gpu::max_at(p, data, n, pos));
  check(gpu::max(p, data, n, v));
  require_true(pos == 1 && bits(v) == bits(tiny));
  check(gpu::reduce<gpu::binary_op::minimum>(p, data, n, 0, v));
  require_true(bits(v) == bits(-tiny));
  check(gpu::reduce<gpu::binary_op::maximum>(p, data, n, nan, v));
  require_true(bits(v) == bits(tiny));
  check(gpu::inclusive_scan<gpu::binary_op::maximum>(p, data, out, n, -T(0)));
  check(out.read(dev, got, n));
  require_true(bits(got[0]) == bits(-T(0)));
  for ( usize i = 1; i < n; ++i ) require_true(bits(got[i]) == bits(tiny));
  check(gpu::exclusive_scan<gpu::binary_op::minimum>(p, data, out, n, T(0)));
  check(out.read(dev, got, n));
  for ( usize i = 0; i < n; ++i ) require_true(bits(got[i]) == bits(i <= 2 ? T(0) : -tiny));
  check(gpu::count(p, data, n, 0, pos));
  require_true(pos == 17);
  check(gpu::count(p, data, n, tiny, pos));
  require_true(pos == 24);
  check(gpu::count(p, data, n, nan, pos));
  require_true(!pos);
  check(gpu::find_last(p, data, n, -tiny, pos));
  require_true(pos == 67);
  check(gpu::mismatch(p, data, other, n, pos));
  require_true(pos == 1);
  check(gpu::adjacent_find(p, data, n, pos));
  require_true(pos == 5);
  check(other.write(dev, pattern + 1, 2));
  check(gpu::search(p, data, other, n, 2, pos));
  require_true(pos == 1);
  check(gpu::search_n(p, data, n, 2, tiny, pos));
  require_true(pos == 5);

  check(gpu::fill(p, out, n + 1, 19));
  check(gpu::unique(p, data, out, n, pos));
  require_true(pos == n - 8);
  check(out.read(dev, got, pos + 1));
  usize written{};
  for ( usize i = 0; i < n; ++i )
    if ( i % 9 != 6 ) require_true(bits(got[written++]) == bits(input[i]));
  require_true(written == pos && got[pos] == 19);
  auto verify = [&]<gpu::predicate P>(T value, usize expected) {
    check(gpu::count_if<P>(p, data, n, value, pos));
    require_true(pos == expected);
    check(gpu::filter<P>(p, data, out, n, value, pos));
    require_true(pos == expected);
    check(gpu::partition<P>(p, data, other, n, value, pos));
    require_true(pos == expected);
    bool partitioned{};
    check(gpu::is_partitioned<P>(p, other, n, value, partitioned));
    require_true(partitioned);
    check(gpu::partition_point<P>(p, other, n, value, pos));
    require_true(pos == expected);
  };
  using enum gpu::predicate;
  verify.template operator()<eq>(tiny, 24);
  verify.template operator()<ne>(0, n - 17);
  verify.template operator()<lt>(0, 16);
  verify.template operator()<le>(0, 33);
  verify.template operator()<gt>(0, 24);
  verify.template operator()<ge>(0, 41);
  verify.template operator()<ne>(nan, n);
  verify.template operator()<ge>(nan, 0);

  check(gpu::clip(p, data, n, 0, tiny));
  check(data.read(dev, got, n));
  for ( usize i = 0; i < n; ++i ) require_true(bits(got[i]) == (bits(input[i]) == bits(-tiny) ? 0 : bits(input[i])));
  check(gpu::sign(p, data, n));
  check(data.read(dev, got, n));
  for ( usize i = 0; i < n; ++i ) require_true(got[i] == T(bits(input[i]) == bits(tiny)));
}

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
  sb::test_case("floating comparisons distinguish subnormals, tie signed zeros and keep NaNs unordered");
  comparisons<float>(dev);
  if ( dev.info().limits.fp64 ) comparisons<double>(dev);
  sb::end_test_case();
  return 1;
}
