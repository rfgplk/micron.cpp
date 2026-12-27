//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/parallel/gpu/sorts.hpp>
#include <micron/sort/radix.hpp>

namespace
{
u32 seed = 0x875321e9;

u32
sample()
{
  seed ^= seed << 13;
  seed ^= seed >> 17;
  return seed ^= seed << 5;
}

template<class T, usize W>
void
sweep(cl::device &dev)
{
  constexpr usize tile = 4 * W, cap = W == 128 ? tile * 515 + 7 : tile * 37 + 7;
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> data;
  gpu::buffer<u32> tag, empty;
  check(gpu::radix(p, data, 0));
  check(gpu::counting(p, data, 0));
  check(gpu::radix_by_key(p, data, tag, 0));
  check(data.allocate(dev, cap + 1));
  check(tag.allocate(dev, cap + 1));
  const auto before = dev.stats();
  require_true(gpu::radix(p, data, cap + 2) == cl::invalid_value);
  require_true(gpu::counting(p, data, cap + 2) == cl::invalid_value);
  require_true(gpu::radix_by_key(p, data, empty, cap) == cl::invalid_value);
  if constexpr ( micron::is_same_v<T, u32> ) require_true(gpu::radix_by_key(p, data, data, cap) == cl::copy_overlap);
  require_true(dev.stats().dispatches == before.dispatches);
  const usize sizes[] = { 1, 2, 3, 4, 5, tile - 1, tile, tile + 1, 2 * tile - 3, cap };
  for ( usize n : sizes ) {
    micron::vector<T> input(n + 1), sorted(n), got(n + 1);
    micron::vector<u32> ids(n + 1);
    for ( usize i = 0; i < n; ++i ) {
      const u64 r = (u64(sample()) << 32) | sample();
      input[i] = static_cast<T>(i % 7 == 0 ? 0 : r);
    }
    input[0] = micron::numeric_limits<T>::max();
    if ( n > 1 ) input[1] = micron::numeric_limits<T>::min();
    input[n] = T(77);
    auto reference = [&] {
      for ( usize i = 0; i < n; ++i ) sorted[i] = input[i];
      micron::sort::radix(sorted);
      check(data.write(dev, input.data(), n + 1));
    };
    auto verify = [&] {
      check(data.read(dev, got.data(), n + 1));
      for ( usize i = 0; i < n; ++i ) {
        if ( got[i] != sorted[i] ) {
          sb::print("sort mismatch at ", i, " length ", n, " width ", W);
          require_true(false);
        }
      }
      require_true(got[n] == input[n]);
    };
    reference();
    auto now = dev.stats();
    check(gpu::radix(p, data, n));
    require_true(dev.stats().blocking_calls == now.blocking_calls && dev.stats().downloaded_bytes == now.downloaded_bytes);
    verify();
    if ( n > tile ) {
      reference();
      check(gpu::counting(p, data, n));
      verify();
    }
    for ( usize i = 0; i <= n; ++i ) ids[i] = static_cast<u32>(i);
    check(tag.write(dev, ids.data(), n + 1));
    reference();
    now = dev.stats();
    check(gpu::radix_by_key(p, data, tag, n));
    require_true(dev.stats().blocking_calls == now.blocking_calls);
    verify();
    check(tag.read(dev, ids.data(), n + 1));
    for ( usize i = 0; i < n; ++i ) {
      require_true(ids[i] < n && got[i] == input[ids[i]]);
      if ( i && got[i] == got[i - 1] ) require_true(ids[i - 1] < ids[i]);
    }
    require_true(ids[n] == n);
    check(data.write(dev, input.data(), n + 1));
    for ( usize i = 0; i < n; ++i ) sorted[i] = input[i];
    micron::sort::radix(sorted, [](T x) { return x & 15; });
    check(gpu::radix<"x&15">(p, data, n));
    verify();
    const u32 spans[] = { 1, 2, 97, 257, 1001 };
    for ( u32 span : spans ) {
      for ( usize i = 0; i < n; ++i ) input[i] = static_cast<T>(micron::numeric_limits<T>::max() - T(sample() % span));
      reference();
      check(gpu::counting(p, data, n));
      verify();
    }
    if ( n >= 16384 ) {
      input[0] = 0;
      for ( usize i = 1; i < n; ++i ) input[i] = 65535;
      reference();
      check(gpu::counting(p, data, n));
      verify();
    }
    if ( n == cap ) {
      for ( usize i = 0; i < n; ++i ) {
        input[i] = static_cast<T>((n - i) / tile);
        ids[i] = static_cast<u32>(i);
      }
      check(tag.write(dev, ids.data(), n));
      reference();
      check(gpu::radix_by_key(p, data, tag, n));
      verify();
      check(tag.read(dev, ids.data(), n));
      for ( usize i = 0; i < n; ++i ) {
        require_true(ids[i] < n && got[i] == input[ids[i]]);
        if ( i && got[i - 1] == got[i] ) require_true(ids[i - 1] < ids[i]);
      }
    }
    if constexpr ( micron::is_signed_v<T> ) {
      for ( usize i = 0; i < n; ++i ) input[i] = static_cast<T>(sample() % 17) - 8;
      reference();
      check(gpu::counting(p, data, n));
      verify();
    }
  }
}
}      // namespace

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("stable radix permutations projected integer keys dense histograms and wide spans");
  sweep<u32, 128>(dev);
  sweep<i32, 32>(dev);
  sweep<u64, 2>(dev);
  sweep<i64, 64>(dev);
  sb::end_test_case();
  return 1;
}
