//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/parallel/gpu/ordered.hpp>

namespace
{
template<class T>
bool
less(T a, T b)
{
  if constexpr ( micron::is_floating_point_v<T> )
    if ( __builtin_isnan(b) ) return !__builtin_isnan(a);
  return a < b;
}

template<class T, usize W>
void
sweep(cl::device &dev)
{
  constexpr usize cap = 32 * W + 9, m = 2 * W + 11;
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> a, b, yes, no, empty;
  gpu::buffer<u32> first, last;
  micron::vector<T> x(cap), y(m), h(cap);
  micron::vector<u32> keys(m + 1);
  check(a.allocate(dev, cap));
  check(b.allocate(dev, m));
  check(yes.allocate(dev, cap));
  check(no.allocate(dev, cap));
  check(first.allocate(dev, m + 1));
  check(last.allocate(dev, m + 1));
  for ( usize i = 0; i < cap; ++i ) x[i] = static_cast<T>(i / 5 * 2);
  for ( usize i = 0; i < m; ++i ) y[i] = static_cast<T>((i * 317) % cap);
  if constexpr ( micron::is_floating_point_v<T> ) {
    x[0] = -T(0);
    x[cap - 2] = T(__builtin_inf());
    x[cap - 1] = T(__builtin_nan(""));
    y[1] = T(__builtin_nan("1"));
    y[2] = T(__builtin_inf());
    y[3] = -T(__builtin_inf());
    y[4] = -T(0);
  }
  check(a.write(dev, x.data(), cap));
  check(b.write(dev, y.data(), m));
  check(dev.fill(first.storage(), ~0u, (m + 1) * sizeof(u32)));
  check(dev.fill(last.storage(), ~0u, (m + 1) * sizeof(u32)));
  const auto before = dev.stats();
  require_true(gpu::equal_range(p, a, b, first, first, cap, m) == cl::copy_overlap);
  require_true(gpu::lower_bound(p, a, b, first, cap + 1, m) == cl::invalid_value);
  require_true(gpu::binary_search(p, a, b, last, cap, m + 1) == cl::invalid_value);
  if constexpr ( micron::is_same_v<T, u32> ) {
    require_true(gpu::lower_bound(p, a, b, a, cap, m) == cl::copy_overlap);
    require_true(gpu::upper_bound(p, a, b, b, cap, m) == cl::copy_overlap);
    require_true(gpu::partition_copy<gpu::predicate::eq>(p, a, yes, no, cap, 0, no) == cl::copy_overlap);
  }
  usize count = 91;
  require_true(gpu::partition_copy<gpu::predicate::lt>(p, a, no, no, cap, 0, count) == cl::copy_overlap);
  require_true(gpu::partition_copy<gpu::predicate::lt>(p, a, a, no, cap, 0, count) == cl::copy_overlap);
  require_true(gpu::partition_copy<gpu::predicate::eq>(p, a, yes, b, cap, 0, count) == cl::invalid_value);
  check(gpu::equal_range(p, empty, empty, first, last, 0, 0));
  require_true(count == 91 && before.dispatches == dev.stats().dispatches);
  const usize sizes[] = { 0, 1, 3, 4, 5, 4 * W - 1, 4 * W, 4 * W + 1, 32 * W, 32 * W + 1, cap };
  for ( usize n : sizes ) {
    auto verify = [&](auto &out, u32 mode) {
      check(out.read(dev, keys.data(), m + 1));
      for ( usize j = 0; j < m; ++j ) {
        usize lo = 0;
        while ( lo < n && less(x[lo], y[j]) ) ++lo;
        usize hi = lo;
        while ( hi < n && !less(y[j], x[hi]) ) ++hi;
        require_true(keys[j] == (mode == 0 ? lo : mode == 1 ? hi : hi != lo));
      }
      require_true(keys[m] == ~0u);
    };
    check(gpu::lower_bound(p, a, b, first, n, m));
    verify(first, 0);
    check(gpu::upper_bound(p, a, b, first, n, m));
    verify(first, 1);
    check(gpu::binary_search(p, a, b, first, n, m));
    verify(first, 2);
    check(gpu::equal_range(p, n ? a : empty, b, first, last, n, m));
    verify(first, 0);
    verify(last, 1);
  }
  check(dev.fill(a.storage(), T(5), cap * sizeof(T)));
  check(dev.fill(b.storage(), T(5), m * sizeof(T)));
  check(gpu::equal_range(p, a, b, first, last, cap, m));
  check(first.read(dev, keys.data(), m));
  for ( usize j = 0; j < m; ++j ) require_true(keys[j] == 0);
  check(last.read(dev, keys.data(), m));
  for ( usize j = 0; j < m; ++j ) require_true(keys[j] == cap);
  u32 state = 57621;
  for ( usize i = 0; i < cap; ++i ) {
    state = 1664525u * state + 1013904223u;
    x[i] = static_cast<T>((state >> 8) % 17);
  }
  check(a.write(dev, x.data(), cap));
  for ( usize n : sizes )
    for ( u32 limit = 0; limit <= 18; limit += 9 ) {
      T key = T(limit);
      check(dev.fill(yes.storage(), T(99), cap * sizeof(T)));
      check(dev.fill(no.storage(), T(99), cap * sizeof(T)));
      auto start = dev.stats();
      check(gpu::partition_copy<gpu::predicate::lt>(p, a, yes, no, n, key, first));
      require_true(dev.stats().blocking_calls == start.blocking_calls);
      u32 got{};
      check(first.read(dev, &got, 1));
      auto verify = [&](auto &out, bool keep) {
        check(out.read(dev, h.data(), cap));
        usize k = 0;
        for ( usize i = 0; i < n; ++i )
          if ( (x[i] < key) == keep ) require_true(h[k++] == x[i]);
        require_true(k == (keep ? got : n - got));
        for ( ; k < cap; ++k ) require_true(h[k] == 99);
      };
      verify(yes, true);
      verify(no, false);
      check(dev.fill(yes.storage(), T(99), cap * sizeof(T)));
      check(dev.fill(no.storage(), T(99), cap * sizeof(T)));
      check(gpu::partition_copy<gpu::predicate::ge>(p, a, yes, no, n, key, count));
      require_true(count == n - got);
      verify(no, true);
      verify(yes, false);
    }
}
}      // namespace

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("batch bounds and stable complementary outputs");
  sweep<u32, 128>(dev);
  sweep<i64, 2>(dev);
  sweep<float, 32>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 64>(dev);
  sb::end_test_case();
  return 1;
}
