//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu_sort.hpp"
#include <micron/algorithm/gpu/select.hpp>

namespace
{
using namespace gpu_sort_reference;

static_assert(gpu::__select::remaining(33, 8, 3) == 7);
static_assert(gpu::__select::remaining(48, 8, 8) == 24);
static_assert(gpu::__select::remaining(5, 8, 6) == 5);

template<class T, usize W>
void
sweep(cl::device &dev)
{
  constexpr usize tile = 4 * W, cap = 17 * tile + 13;
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> data, out, empty;
  micron::vector<T> input(cap), sorted(cap), got(cap), temp(cap);
  micron::vector<bits<T>> bits_a(cap), bits_b(cap), scratch(cap);
  check(data.allocate(dev, cap));
  check(out.allocate(dev, cap));

  const auto before = dev.stats();
  check(gpu::partial_sort_copy(p, empty, empty, 0, 0));
  check(gpu::partial_sort(p, data, cap, 0));
  check(gpu::top_k(p, data, empty, cap, 0));
  require_true(gpu::top_k(p, data, data, 1, 1) == cl::copy_overlap);
  require_true(gpu::partial_sort_copy(p, data, empty, 3, 1) == cl::invalid_value);
  require_true(gpu::partial_sort(p, data, 2, 3) == cl::invalid_value);
  require_true(gpu::partial_sort(p, data, cap + 1, 1) == cl::invalid_value);
  require_true(gpu::nth_element(p, data, cap, cap) == cl::invalid_value);
  T selected = 29;
  require_true(gpu::quickselect(p, empty, 0, 0, selected) == cl::invalid_value);
  require_true(selected == T(29) && dev.stats().dispatches == before.dispatches);

  auto verify = [&](usize n, usize k) {
    for ( usize i = 0; i < n; ++i ) {
      input[i] = sorted[i] = sample<T>(i);
      bits_a[i] = __builtin_bit_cast(bits<T>, input[i]);
    }
    input[n] = T(77);
    reference(sorted.data(), temp.data(), n);
    reference(bits_a.data(), scratch.data(), n);
    check(data.write(dev, input.data(), n + 1));
    check(dev.fill(out.storage(), T(77), (n + 1) * sizeof(T)));
    auto stats = dev.stats();
    check(gpu::partial_sort_copy(p, data, out, n, k));
    require_true(dev.stats().blocking_calls == stats.blocking_calls);
    check(out.read(dev, got.data(), n + 1));
    compare(got.data(), sorted.data(), k);
    for ( usize i = k; i <= n; ++i ) require_true(got[i] == 77);
    check(gpu::top_k(p, data, out, n, k));
    check(out.read(dev, got.data(), n + 1));
    for ( usize i = 0; i < k; ++i ) temp[i] = sorted[n - i - 1];
    compare(got.data(), temp.data(), k);
    for ( usize i = k; i <= n; ++i ) require_true(got[i] == 77);
    check(data.read(dev, got.data(), n + 1));
    compare(got.data(), input.data(), n + 1);

    auto permutation = [&](auto &buf) {
      check(buf.read(dev, got.data(), n + 1));
      require_true(got[n] == 77);
      for ( usize i = 0; i < n; ++i ) bits_b[i] = __builtin_bit_cast(bits<T>, got[i]);
      reference(bits_b.data(), scratch.data(), n);
      compare(bits_b.data(), bits_a.data(), n);
    };
    check(data.copy_to(dev, out, n + 1));
    check(gpu::partial_sort(p, out, n, k));
    permutation(out);
    compare(got.data(), sorted.data(), k);
    for ( usize i = k; i < n; ++i ) require_true(!less(got[i], sorted[k - 1]));
    check(gpu::quickselect(p, data, n, k - 1, selected));
    compare(&selected, sorted.data() + k - 1, 1);
    permutation(data);
    for ( usize i = 0; i + 1 < k; ++i ) require_true(!less(selected, got[i]));
    for ( usize i = k; i < n; ++i ) require_true(!less(got[i], selected));
  };

  const usize sizes[] = { 1, 2, 3, tile - 1, tile, tile + 1, 2 * tile - 1, 2 * tile, 2 * tile + 1, 3 * tile, 5 * tile + 3, cap - 1 };
  for ( usize n : sizes ) {
    verify(n, 1);
    verify(n, n);
    verify(n, (n + 2) / 3);
  }
  for ( usize i = 0; i < 13; ++i ) {
    const usize n = 1 + random_word() % (cap - 1);
    verify(n, 1 + random_word() % n);
  }
}

void
host(cl::device &dev)
{
  namespace g = micron::gpu;
  g::workspace<i32> ws(dev);
  micron::vector<i32> input{ 5, 4, -2, 9, 0, 5 }, out(3);
  const auto before = dev.stats();
  require_true(g::quickselect(ws, input, 2, input[0]) == cl::copy_overlap);
  require_true(g::quickselect(ws, input, 2, input[5]) == cl::copy_overlap);
  require_true(input[0] == 5 && input[2] == -2 && input[5] == 5);
  require_true(dev.stats().uploaded_bytes == before.uploaded_bytes && dev.stats().dispatches == before.dispatches);
  check(g::quickselect(ws, input, 2, input[2]));
  require_true(input[2] == 4);
  require_true(g::top_k(ws, input, out, 4) == cl::invalid_value);
  require_true(g::partial_sort(ws, input, 7) == cl::invalid_value);
  require_true(g::nth_element(ws, input, 6) == cl::invalid_value);
  check(g::partial_sort_copy(ws, input, out, 3));
  require_true(out[0] == -2 && out[1] == 0 && out[2] == 4);
  check(g::top_k(ws, input, out, 3));
  require_true(out[0] == 9 && out[1] == 5 && out[2] == 5);
  check(g::partial_sort(ws, input, 2));
  require_true(input[0] == -2 && input[1] == 0);
  check(g::nth_element(ws, input, 3));
  require_true(input[3] == 5);
  i32 selected{};
  check(g::quickselect(ws, input, 2, selected));
  require_true(selected == 4 && input[2] == 4);
}
}      // namespace

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("bounded merge selection and exact tail permutations");
  sweep<u32, 128>(dev);
  sweep<i64, 2>(dev);
  sweep<float, 32>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 64>(dev);
  host(dev);
  sb::end_test_case();
  return 1;
}
