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
  constexpr usize cap = W * 9 + 17, size = 2 * cap + 1;
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> a, b, out, empty;
  gpu::buffer<u32> ta, tb, tags, count, missing;
  micron::vector<T> x(cap), y(cap), expected(size), got(size);
  micron::vector<u32> keys(size);
  check(a.allocate(dev, cap));
  check(b.allocate(dev, cap));
  check(out.allocate(dev, size));
  check(ta.allocate(dev, cap));
  check(tb.allocate(dev, cap));
  check(tags.allocate(dev, size));
  check(count.allocate(dev, 1));
  for ( usize i = 0; i < cap; ++i ) {
    keys[i] = u32(i);
    keys[i + cap] = u32(cap + i);
  }
  check(ta.write(dev, keys.data(), cap));
  check(tb.write(dev, keys.data() + cap, cap));

  usize n = 91;
  const auto before = dev.stats();
  require_true(gpu::set_union(p, a, b, a, 1, 2, n) == cl::copy_overlap);
  require_true(gpu::set_difference(p, a, b, empty, 1, 2, n) == cl::invalid_value);
  require_true(gpu::set_intersection(p, a, b, out, cap + 1, 2, n) == cl::invalid_value);
  require_true(gpu::set_symmetric_difference(p, a, b, out, 1, 2, missing) == cl::invalid_value);
  require_true(gpu::merge_by_key(p, a, ta, b, tb, out, ta, 1, 2) == cl::copy_overlap);
  require_true(gpu::merge_by_key(p, a, ta, b, missing, out, tags, 1, 2) == cl::invalid_value);
  if constexpr ( micron::is_same_v<T, u32> ) {
    require_true(gpu::merge_by_key(p, a, ta, b, tb, out, out, 1, 2) == cl::copy_overlap);
    require_true(gpu::set_intersection(p, a, b, out, 1, 2, out) == cl::copy_overlap);
  }
  require_true(n == 91 && dev.stats().dispatches == before.dispatches);
  check(gpu::set_intersection(p, empty, b, empty, 0, cap, n));
  require_true(!n);

  auto verify = [&](usize na, usize nb) {
    auto check_out = [&](usize len) {
      check(out.read(dev, got.data(), size));
      compare(got.data(), expected.data(), len);
      for ( usize i = len; i < size; ++i ) require_true(got[i] == T(77));
    };
    auto reset = [&] { check(dev.fill(out.storage(), T(77), size * sizeof(T))); };
    auto *l = x.data(), *r = y.data(), *dst = expected.data();
    bool answer{};
    check(gpu::includes(p, a, b, na, nb, answer));
    require_true(answer == micron::includes(l, l + na, r, r + nb, less<T>));
    check(gpu::lexicographical_compare(p, a, b, na, nb, answer));
    require_true(answer == micron::lexicographical_compare(l, l + na, r, r + nb, less<T>));
    reset();
    auto stats = dev.stats();
    check(gpu::set_union(p, a, b, out, na, nb, count));
    require_true(stats.blocking_calls == dev.stats().blocking_calls);
    u32 value{};
    check(count.read(dev, &value, 1));
    require_true(value == usize(micron::set_union(l, l + na, r, r + nb, dst, less<T>) - dst));
    check_out(value);
    reset();
    check(gpu::set_difference(p, a, b, out, na, nb, n));
    require_true(n == usize(micron::set_difference(l, l + na, r, r + nb, dst, less<T>) - dst));
    check_out(n);
    reset();
    check(gpu::set_intersection(p, a, b, out, na, nb, n));
    require_true(n == usize(micron::set_intersection(l, l + na, r, r + nb, dst, less<T>) - dst));
    check_out(n);
    reset();
    check(gpu::set_symmetric_difference(p, a, b, out, na, nb, n));
    require_true(n == usize(micron::set_symmetric_difference(l, l + na, r, r + nb, dst, less<T>) - dst));
    check_out(n);
    reset();
    check(gpu::merge_by_key(p, a, ta, b, tb, out, tags, na, nb));
    if ( na + nb ) check(tags.read(dev, keys.data(), na + nb));
    usize i = 0, j = 0;
    for ( usize k = 0; k < na + nb; ++k ) {
      const bool left = i < na && (j == nb || !less(y[j], x[i]));
      require_true(keys[k] == (left ? i : cap + j));
      expected[k] = left ? x[i++] : y[j++];
    }
    check_out(na + nb);
  };

  u32 seed = 0x53c7849;
  for ( usize i = 0; i < cap; ++i ) {
    seed = seed * 1664525u + 1013904223u;
    x[i] = T((i ? x[i - 1] : T(0)) + ((seed >> 27) & 1u));
    y[i] = T((i ? y[i - 1] : T(0)) + ((seed >> 28) & 1u));
  }
  check(a.write(dev, x.data(), cap));
  check(b.write(dev, y.data(), cap));
  const usize sizes[] = { 0, 1, 3, 4, 4 * W - 1, 4 * W, 4 * W + 1, cap };
  for ( usize m : sizes ) verify(m, m);
  verify(0, cap);
  verify(cap, 0);
  verify(1, cap);
  verify(cap, 3);
  verify(cap, cap - W);
  for ( usize i = 0; i < cap; ++i ) {
    x[i] = T(0);
    y[i] = T(0);
    if constexpr ( micron::is_floating_point_v<T> ) {
      if ( i & 1 ) x[i] = -T(0);
      if ( !(i & 1) ) y[i] = -T(0);
      if ( i >= cap / 2 ) x[i] = T(__builtin_nan("1"));
      if ( i >= cap / 3 ) y[i] = T(__builtin_nan("2"));
    }
  }
  check(a.write(dev, x.data(), cap));
  check(b.write(dev, y.data(), cap));
  verify(cap, cap);
  verify(cap - 1, cap / 3);
  verify(cap / 3, cap - 1);
}

template<class T, usize W>
void
partitions(cl::device &dev)
{
  constexpr usize cap = 33 * W + 7;
  constexpr auto lt = gpu::predicate::lt;
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> in, out;
  gpu::buffer<u32> count;
  micron::vector<T> x(cap), h(cap);
  check(in.allocate(dev, cap));
  check(out.allocate(dev, cap));
  check(count.allocate(dev, 1));
  for ( usize i = 0; i < cap; ++i ) x[i] = T((i * 193) % 17);
  check(in.write(dev, x.data(), cap));
  usize pos{};
  require_true(gpu::partition<lt>(p, in, out, cap + 1, 5, pos) == cl::invalid_value);
  if constexpr ( micron::is_same_v<T, u32> ) {
    require_true(gpu::partition<lt>(p, in, out, cap, 5, out) == cl::copy_overlap);
    require_true(gpu::partition_point<lt>(p, in, cap, 5, in) == cl::copy_overlap);
  }
  const usize sizes[] = { 0, 1, W - 1, W, 4 * W - 1, 4 * W, 4 * W + 1, 32 * W, cap };
  for ( usize n : sizes ) {
    for ( int threshold = 0; threshold <= 18; threshold += 9 ) {
      const T value = T(threshold);
      bool valid{};
      check(gpu::is_partitioned<lt>(p, in, n, value, valid));
      require_true(valid == micron::is_partitioned(x.data(), x.data() + n, [=](T t) { return t < value; }));
      check(dev.fill(out.storage(), T(99), cap * sizeof(T)));
      const auto stats = dev.stats();
      check(gpu::partition<lt>(p, in, out, n, value, count));
      require_true(dev.stats().blocking_calls == stats.blocking_calls);
      u32 split{};
      check(count.read(dev, &split, 1));
      check(out.read(dev, h.data(), cap));
      usize k = 0;
      for ( usize i = 0; i < n; ++i )
        if ( x[i] < value ) require_true(h[k++] == x[i]);
      require_true(k == split);
      for ( usize i = 0; i < n; ++i )
        if ( x[i] >= value ) require_true(h[k++] == x[i]);
      for ( ; k < cap; ++k ) require_true(h[k] == 99);
      check(gpu::is_partitioned<lt>(p, out, n, value, valid));
      require_true(valid);
      check(gpu::partition_point<lt>(p, out, n, value, pos));
      require_true(pos == split);
      if ( n ) check(in.copy_to(dev, out, n));
      check(gpu::partition<gpu::predicate::ge>(p, out, n, value, pos));
      require_true(pos == n - split);
      check(gpu::partition_point<gpu::predicate::ge>(p, out, n, value, count));
      check(count.read(dev, &split, 1));
      require_true(pos == split);
    }
  }
}

void
hierarchy(cl::device &dev)
{
  constexpr usize n = 65539;
  gpu::plan<u32, 16> p(dev);
  gpu::buffer<u32> a, b, out, count;
  check(a.allocate(dev, n));
  check(b.allocate(dev, n));
  check(out.allocate(dev, 2 * n));
  check(count.allocate(dev, 1));
  micron::vector<u32> input(n), result(2 * n);
  for ( usize i = 0; i < n; ++i ) input[i] = u32(2 * i);
  check(a.write(dev, input.data(), n));
  for ( usize i = 0; i < n; ++i ) ++input[i];
  check(b.write(dev, input.data(), n));
  const auto stats = dev.stats();
  check(gpu::set_symmetric_difference(p, a, b, out, n, n, count));
  require_true(dev.stats().blocking_calls == stats.blocking_calls);
  u32 length{};
  check(count.read(dev, &length, 1));
  require_true(length == 2 * n);
  check(out.read(dev, result.data(), length));
  for ( usize i = 0; i < length; ++i ) require_true(result[i] == i);
  usize size{};
  check(gpu::set_difference(p, a, a, out, n, n, size));
  require_true(!size);
  check(gpu::set_intersection(p, a, b, out, n, n, size));
  require_true(!size);
  check(gpu::partition<gpu::predicate::eq>(p, out, length, 1, size));
  require_true(size == 1);
  check(out.read(dev, result.data(), length));
  require_true(result[0] == 1 && result[1] == 0);
  for ( usize i = 2; i < length; ++i ) require_true(result[i] == i);
}

void
host(cl::device &dev)
{
  namespace g = micron::gpu;
  g::workspace<i32> ws(dev);
  micron::vector<i32> a{ -3, -1, 0, 0, 8 }, b{ -3, 0, 0, 0 }, out(9), small(2);
  usize n{};
  bool answer{};
  require_true(g::set_union(ws, a, b, small, n) == cl::invalid_value);
  check(g::set_union(ws, a, b, out, n));
  require_true(n == 6 && out[5] == 8);
  check(g::set_intersection(ws, a, b, out, n));
  require_true(n == 3 && out[0] == -3 && out[2] == 0);
  check(g::set_difference(ws, a, b, out, n));
  require_true(n == 2 && out[0] == -1 && out[1] == 8);
  check(g::set_symmetric_difference(ws, a, b, out, n));
  require_true(n == 3 && out[1] == 0);
  check(g::includes(ws, a, b, answer));
  require_true(!answer);
  check(g::includes(ws, a, a, answer));
  require_true(answer);
  check(g::lexicographical_compare(ws, a, b, answer));
  require_true(answer);
  constexpr auto ge = gpu::predicate::ge;
  check(g::partition<ge>(ws, a, 0, n));
  require_true(n == 3 && a[0] == 0 && a[2] == 8 && a[3] == -3);
  check(g::is_partitioned<ge>(ws, a, 0, answer));
  require_true(answer);
  check(g::partition_point<ge>(ws, a, 0, n));
  require_true(n == 3);

  g::workspace<usize> indices(dev);
  micron::vector<usize> left{ 2, 4, 6 }, right{ 1, 3, 5 }, dst(7, 42), empty;
  const auto before = dev.stats();
  require_true(g::set_union(indices, left, right, dst, dst[0]) == cl::copy_overlap);
  require_true(g::set_intersection(indices, left, right, dst, dst[1]) == cl::copy_overlap);
  require_true(g::set_difference(indices, left, right, dst, dst[2]) == cl::copy_overlap);
  require_true(g::set_symmetric_difference(indices, left, right, dst, dst[5]) == cl::copy_overlap);
  require_true(g::partition<ge>(indices, left, 4, left[1]) == cl::copy_overlap);
  require_true(dev.stats().uploaded_bytes == before.uploaded_bytes && dev.stats().dispatches == before.dispatches);
  for ( usize v : dst ) require_true(v == 42);
  require_true(left[0] == 2 && left[1] == 4 && left[2] == 6);
  check(g::set_union(indices, left, right, dst, dst[6]));
  require_true(dst[6] == 6 && dst[0] == 1 && dst[5] == 6);
  check(g::set_union(indices, empty, right, dst, right[0]));
  require_true(right[0] == 3 && dst[0] == 1 && dst[1] == 3 && dst[2] == 5);
  check(g::set_difference(indices, left, empty, dst, left[1]));
  require_true(left[1] == 3 && dst[0] == 2 && dst[1] == 4 && dst[2] == 6);
}
}      // namespace

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("stable multiset operations and tagged merge");
  sweep<u32, 128>(dev);
  sweep<i64, 2>(dev);
  sweep<float, 32>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 64>(dev);
  sb::end_test_case();
  sb::test_case("stable partition and transition queries");
  hierarchy(dev);
  partitions<u32, 128>(dev);
  partitions<float, 2>(dev);
  host(dev);
  sb::end_test_case();
  return 1;
}
