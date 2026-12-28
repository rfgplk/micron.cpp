//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/parallel/gpu/numeric.hpp>

namespace
{
using enum gpu::predicate;

static_assert(micron::is_same_v<gpu::accumulator_t<i32>, i64>);
static_assert(micron::is_same_v<gpu::accumulator_t<u32>, u64>);
static_assert(micron::is_same_v<gpu::accumulator_t<float>, float>);

u32 seed = 0xc018aafb;

u32
sample()
{
  seed ^= seed << 13;
  seed ^= seed >> 17;
  return seed ^= seed << 5;
}

template<class T, usize W>
void
oracle(gpu::plan<T, W> &p, const gpu::buffer<T> &a, const gpu::buffer<T> &b, const T *x, const T *y, usize n, T key)
{
  using acc = gpu::accumulator_t<T>;
  acc total{}, dot = 13;
  usize lo{}, hi{}, first = n, last = n, diff = n, pair = n, lower = n, above = n, less_equal{}, same{};
  bool sorted = true;
  for ( usize i = 0; i < n; ++i ) {
    total += static_cast<acc>(x[i]);
    dot += static_cast<acc>(x[i]) * static_cast<acc>(y[i]);
    if ( x[i] < x[lo] ) lo = i;
    if ( x[i] > x[hi] ) hi = i;
    if ( x[i] == key ) {
      if ( first == n ) first = i;
      last = i;
      ++same;
    }
    if ( x[i] <= key ) ++less_equal;
    if ( x[i] < key && lower == n ) lower = i;
    if ( x[i] > key ) above = i;
    if ( x[i] != y[i] && diff == n ) diff = i;
    if ( i && x[i - 1] == x[i] && pair == n ) pair = i - 1;
    if ( i && x[i - 1] > x[i] ) sorted = false;
  }
  acc r{};
  usize at{};
  T v{};
  double avg{};
  bool ok{};
  check(gpu::sum(p, a, n, r));
  require_true(r == total);
  check(gpu::reduce<gpu::reduction::sum>(p, a, n, 11, r));
  require_true(r == total + 11);
  check(gpu::inner_product(p, a, b, n, 13, r));
  require_true(r == dot);
  check(gpu::mean(p, a, n, avg));
  require_true(avg == (n ? static_cast<double>(total) / static_cast<double>(n) : 0));
  check(gpu::min(p, a, n, v));
  require_true(v == (n ? x[lo] : T{}));
  check(gpu::max(p, a, n, v));
  require_true(v == (n ? x[hi] : T{}));
  check(gpu::min_at(p, a, n, at));
  require_true(at == lo);
  check(gpu::max_at(p, a, n, at));
  require_true(at == hi);
  check(gpu::count(p, a, n, key, at));
  require_true(at == same);
  check(gpu::find(p, a, n, key, at));
  require_true(at == first);
  check(gpu::find_last(p, a, n, key, at));
  require_true(at == last);
  check(gpu::contains(p, a, n, key, ok));
  require_true(ok == (same != 0));
  check(gpu::mismatch(p, a, b, n, at));
  require_true(at == diff);
  check(gpu::equal(p, a, b, n, ok));
  require_true(ok == (diff == n));
  check(gpu::adjacent_find(p, a, n, at));
  require_true(at == pair);
  check(gpu::is_sorted(p, a, n, ok));
  require_true(ok == sorted);
  check(gpu::count_if<le>(p, a, n, key, at));
  require_true(at == less_equal);
  check(gpu::find_if<lt>(p, a, n, key, at));
  require_true(at == lower);
  check(gpu::find_if_not<ge>(p, a, n, key, at));
  require_true(at == lower);
  check(gpu::find_last_if<gt>(p, a, n, key, at));
  require_true(at == above);
  check(gpu::find_last_if_not<le>(p, a, n, key, at));
  require_true(at == above);
  check(gpu::any_of<gt>(p, a, n, key, ok));
  require_true(ok == (above != n));
  check(gpu::none_of<lt>(p, a, n, key, ok));
  require_true(ok == (lower == n));
  check(gpu::all_of<ne>(p, a, n, key, ok));
  require_true(ok == (same == 0));

  const usize length = sample() % 9;
  usize pat = n, run = n;
  for ( usize i = 0; i + length <= n; ++i ) {
    bool match = true, repeated = true;
    for ( usize j = 0; j < length; ++j ) {
      match &= x[i + j] == y[j];
      repeated &= x[i + j] == key;
    }
    if ( pat == n && match ) pat = i;
    if ( run == n && repeated ) run = i;
  }
  check(gpu::search(p, a, b, n, length, at));
  require_true(at == pat);
  check(gpu::search_n(p, a, n, length, key, at));
  require_true(at == run);
}

template<class T, usize W>
void
sweep(cl::device &dev)
{
  constexpr usize tile = 4 * W, cap = 2048 * tile + 39;
  micron::vector<T> x(cap), y(cap);
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> a, b;
  auto before = dev.stats();
  oracle(p, a, b, x.data(), y.data(), 0, T{});
  require_true(dev.stats().dispatches == before.dispatches && dev.stats().allocations == before.allocations);
  check(a.allocate(dev, cap));
  usize at = 42;
  gpu::accumulator_t<T> total = 23;
  require_true(gpu::sum(p, a, cap + 1, total) == cl::invalid_value && total == 23);
  require_true(gpu::inner_product(p, a, b, cap, 0, total) == cl::invalid_value && total == 23);
  require_true(gpu::find(p, a, cap + 1, 0, at) == cl::invalid_value && at == 42);
  require_true(gpu::search(p, a, b, cap, 1, at) == cl::invalid_value && at == 42);
  require_true(gpu::max_at(p, a, micron::numeric_limits<usize>::max(), at) == cl::invalid_value && at == 42);
  check(gpu::search(p, a, b, cap, 0, at));
  require_true(at == 0);
  check(gpu::search_n(p, a, cap, cap + 1, 0, at));
  require_true(at == cap && dev.stats().dispatches == before.dispatches);
  check(b.allocate(dev, cap));
  const usize sizes[] = { 1, 2, 3, W - 1, W, W + 1, tile - 1, tile, tile + 1, 2 * tile, 2 * tile + 1, 2 * tile + 7, 1024 * tile + 39, cap };
  for ( usize n : sizes ) {
    for ( usize i = 0; i < n; ++i ) {
      const auto shift = micron::is_signed_v<T> ? 3 : 0;
      x[i] = static_cast<T>(static_cast<i32>(sample() % 7) - shift);
      y[i] = x[i];
    }
    if ( n & 1 ) y[n - 1] += 1;
    check(a.write(dev, x.data(), n));
    check(b.write(dev, y.data(), n));
    oracle(p, a, b, x.data(), y.data(), n, static_cast<T>(sample() % 8));
  }

  for ( usize i = 0; i < cap; ++i ) x[i] = 1;
  x[tile - 1] = 2;
  x[tile] = 3;
  x[cap - 1] = 2;
  const T needle[] = { 2, 3 };
  check(a.write(dev, x.data(), cap));
  check(b.write(dev, needle, 2));
  check(gpu::search(p, a, b, cap, 2, at));
  require_true(at == tile - 1);
  check(gpu::search_n(p, a, cap, tile, 1, at));
  require_true(at == tile + 1);
  check(gpu::reduce<gpu::reduction::product>(p, a, cap, 3, total));
  require_true(total == 36);
  before = dev.stats();
  check(gpu::find_last(p, a, cap, 2, at));
  require_true(at == cap - 1);
  require_true(dev.stats().dispatches == before.dispatches + 2 && dev.stats().allocations == before.allocations);
  require_true(dev.stats().uploaded_bytes == before.uploaded_bytes
               && dev.stats().downloaded_bytes == before.downloaded_bytes + sizeof(u32));
}

template<class T>
void
floating_means(cl::device &dev)
{
  using U = micron::conditional_t<sizeof(T) == 4, u32, u64>;
  constexpr T high = micron::numeric_limits<T>::max(), tiny = __builtin_bit_cast(T, U(1));
  constexpr T low = sizeof(T) == 4 ? T(0x1p-126f) : T(0x1p-1022);
  constexpr T largest_power = sizeof(T) == 4 ? T(0x1p126f) : T(0x1p1022);
  constexpr T values[] = { tiny, tiny * 7, low, largest_power, high };
  constexpr usize counts[] = { 1, 8, 17, 4099 };
  constexpr usize cap = 4099;
  gpu::plan<T, 2> p(dev);
  gpu::buffer<T> in;
  check(in.allocate(dev, cap, cl::buffer_access::read_only));
  auto near = [](T actual, T expected) {
    constexpr double tolerance = sizeof(T) == 4 ? 1e-5 : 1e-12;
    require_true(__builtin_isfinite(actual) && __builtin_fabs(double(actual) / double(expected) - 1) < tolerance);
  };
  T am{}, gm{}, hm{};
  for ( T value : values ) {
    check(dev.fill(in.storage(), value, cap * sizeof(T)));
    for ( usize n : counts ) {
      check(gpu::mean(p, in, n, am));
      check(gpu::geomean(p, in, n, gm));
      check(gpu::harmonicmean(p, in, n, hm));
      near(am, value);
      near(gm, value);
      near(hm, value);
    }
  }
  const T pair[] = { low, largest_power, 0, T(__builtin_inf()), T(__builtin_nan("")) };
  check(in.write(dev, pair, 5));
  check(gpu::mean(p, in, 2, am));
  check(gpu::geomean(p, in, 2, gm));
  check(gpu::harmonicmean(p, in, 2, hm));
  near(am, largest_power / 2);
  near(gm, 1);
  near(hm, low * 2);
  check(gpu::geomean(p, in, 3, gm));
  check(gpu::harmonicmean(p, in, 3, hm));
  require_true(!gm && !hm);
  check(gpu::geomean(p, in, 4, gm));
  check(gpu::harmonicmean(p, in, 5, hm));
  require_true(__builtin_isnan(gm) && __builtin_isnan(hm));
  const T subnormal[] = { tiny, tiny * 2 };
  check(in.write(dev, subnormal, 2));
  long double precise{};
  check(gpu::mean(p, in, 2, precise));
  if constexpr ( sizeof(T) == 4 || __LDBL_MIN_EXP__ < __DBL_MIN_EXP__ )
    require_true(precise == static_cast<long double>(tiny) * 1.5L);
  else
    require_true(precise == static_cast<long double>(tiny * 2));
  require_true(gpu::mean(p, in, cap + 1, am) == cl::invalid_value);
  near(am, largest_power / 2);
}

template<class T>
void
narrow_mean(cl::device &dev)
{
  constexpr usize n = 65537;
  gpu::plan<T> p(dev);
  gpu::buffer<T> in;
  check(in.allocate(dev, n));
  check(dev.fill(in.storage(), T(3), n * sizeof(T)));
  f16 result{};
  check(gpu::mean(p, in, n, result));
  require_true(result == 3);
}

template<class T>
void
large_mean(cl::device &dev)
{
  gpu::plan<T, 2> p(dev);
  gpu::buffer<T> in;
  constexpr usize n = 257;
  check(in.allocate(dev, n));
  constexpr T limit = micron::numeric_limits<T>::max();
  check(dev.fill(in.storage(), limit, n * sizeof(T)));
  double mean{};
  constexpr usize counts[] = { 2, n };
  for ( usize count : counts ) {
    check(gpu::mean(p, in, count, mean));
    require_true(__builtin_isfinite(mean) && mean / double(limit) > 0.99999 && mean <= double(limit));
  }
  if constexpr ( micron::is_floating_point_v<T> ) {
    const T edge[] = { limit, limit, -limit, -limit, T(__builtin_inf()), T(-__builtin_inf()) };
    check(in.write(dev, edge, 6));
    check(gpu::mean(p, in, 4, mean));
    require_true(mean == 0);
    check(gpu::mean(p, in, 5, mean));
    require_true(mean == __builtin_inf());
    check(gpu::mean(p, in, 6, mean));
    require_true(__builtin_isnan(mean));
  } else if constexpr ( micron::is_signed_v<T> ) {
    constexpr T low = micron::numeric_limits<T>::min();
    const T edge[] = { low, low, limit, limit };
    check(in.write(dev, edge, 4));
    check(gpu::mean(p, in, 2, mean));
    require_true(mean == double(low));
    check(gpu::mean(p, in, 4, mean));
    require_true(mean == -0.5);
  }
}

void
edge_cases(cl::device &dev)
{
  gpu::plan<i64> pi(dev);
  gpu::buffer<i64> a;
  constexpr i64 limit = micron::numeric_limits<i64>::max();
  const i64 data[] = { limit, 1, -3, 0 };
  check(a.allocate(dev, 4));
  check(a.write(dev, data, 4));
  i64 r{};
  check(gpu::sum(pi, a, 2, r));
  require_true(r == micron::numeric_limits<i64>::min());
  check(gpu::inner_product(pi, a, a, 3, 5, r));
  require_true(r == 16);
  check(gpu::inner_product(pi, a, a, 4, 5, r));
  require_true(r == 16);
  check(gpu::reduce<gpu::reduction::product>(pi, a, 0, 3, r));
  require_true(r == 3);

  gpu::plan<float> pf(dev);
  gpu::buffer<float> b;
  constexpr usize n = 2050;
  micron::vector<float> x(n);
  for ( usize i = 0; i < n; ++i ) x[i] = i & 1 ? 4.0f : 1.0f;
  check(b.allocate(dev, n));
  check(b.write(dev, x.data(), n));
  float v{};
  check(gpu::geomean(pf, b, n, v));
  require_true(v > 1.99999f && v < 2.00001f);
  check(gpu::harmonicmean(pf, b, n, v));
  require_true(v > 1.59999f && v < 1.60001f);
  check(gpu::geomean(pf, b, 0, v));
  require_true(v == 0);
  check(gpu::harmonicmean(pf, b, 0, v));
  require_true(v == 0);
  const float nan = __builtin_nanf("");
  const float edge[] = { 1, nan, 2, 0, -0.0f, nan, 2 };
  check(b.write(dev, edge, 7));
  usize at{};
  check(gpu::min_at(pf, b, 7, at));
  require_true(at == 3);
  check(gpu::max_at(pf, b, 7, at));
  require_true(at == 2);
  check(gpu::find_if_not<ge>(pf, b, 7, 0, at));
  require_true(at == 1);
  check(gpu::find_last_if_not<ge>(pf, b, 7, 0, at));
  require_true(at == 5);
  bool sorted{};
  const float tiny = 0x1p-149f;
  const float ordered[] = { -tiny, 0, -0.0f, tiny, __builtin_inff(), nan, -nan };
  check(b.write(dev, ordered, 7));
  check(gpu::is_sorted(pf, b, 7, sorted));
  require_true(sorted);
  check(b.write(dev, &tiny, 1));
  check(gpu::is_sorted(pf, b, 7, sorted));
  require_true(!sorted);
  check(b.write(dev, &nan, 1));
  check(gpu::is_sorted(pf, b, 7, sorted));
  require_true(!sorted);
  check(gpu::max_at(pf, b, 7, at));
  require_true(at == 0);
}
}      // namespace

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("reductions and search against scalar loops across work group boundaries");
  sweep<i32, 128>(dev);
  sweep<u32, 64>(dev);
  sweep<i64, 128>(dev);
  sweep<u64, 2>(dev);
  sweep<float, 128>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 128>(dev);
  sb::end_test_case();
  sb::test_case("integer wraparound floating means unordered inputs and ties");
  edge_cases(dev);
  large_mean<i64>(dev);
  large_mean<u64>(dev);
  large_mean<float>(dev);
  if ( dev.info().limits.fp64 ) large_mean<double>(dev);
  sb::end_test_case();
  sb::test_case("floating means across the full exponent range and narrower result types");
  floating_means<float>(dev);
  if ( dev.info().limits.fp64 ) floating_means<double>(dev);
  narrow_mean<i32>(dev);
  narrow_mean<u64>(dev);
  narrow_mean<float>(dev);
  sb::end_test_case();
  return 1;
}
