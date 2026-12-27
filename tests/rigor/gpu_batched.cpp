//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/blas/gpu/batched.hpp>

namespace b = micron::math::blas::gpu;

template<class T, usize W>
void
sweep(cl::device &dev)
{
  sb::test_case("batch operations with strided matrices vectors and guards");
  b::plan<T, W> p(dev);
  b::buffer<T> a, x, z;
  constexpr usize cap = 65537;
  for ( auto *buf : { &a, &x, &z } ) check(buf->allocate(dev, cap));
  micron::vector<T> u(cap, 0), v(cap, 0), out(cap, 0);
  u32 state = 0x5ca1ed21;
  auto next = [&] { return state = state * 1664525u + 1013904223u; };
  auto sample = [&] { return T(i32(next() % 13) - 6); };
  for ( usize i = 0; i < cap; ++i ) {
    u[i] = sample();
    v[i] = sample();
  }
  check(a.write(dev, u.data(), cap));
  check(x.write(dev, v.data(), cap));
  for ( usize n : { 1u, 2u, 3u, 7u, 8u, 13u, 16u, 31u, 32u, 33u, 65u, 131u, 513u, 2048u } ) {
    const usize count = 1 + next() % 9;
    const usize s = n == 8 ? n : n + next() % 4, t = n == 8 ? n : n + next() % 5;
    b::batch_view left(a, count, 1, n, n, s), right(x, count, 1, n, n, t);
    check(x.write(dev, v.data(), count * t));
    check(b::dot_batched(p, left, right, z));
    check(z.read(dev, out.data(), count));
    for ( usize i = 0; i < count; ++i ) {
      T sum{};
      for ( usize j = 0; j < n; ++j ) sum += u[i * s + j] * v[i * t + j];
      require_true(out[i] == sum);
    }
    check(b::axpby_batched(p, left, right, 3, -2));
    check(b::axpby_batched(p, right, right, 3, -1));
    check(x.read(dev, out.data(), count * t));
    for ( usize i = 0; i < count * t; ++i ) require_true(out[i] == (i % t < n ? 2 * (3 * u[i / t * s + i % t] - 2 * v[i]) : v[i]));
    check(x.write(dev, v.data(), count * t));
    if ( n > 131 ) continue;
    const usize m = n <= 8 ? 9 : 1 + next() % 27, k = n <= 8 ? 14 : 1 + next() % 35, ld = n + 2, pitch = ld * m + 5, total = count * pitch;
    b::batch_view c(z, count, m, n, ld, pitch);
    auto reset = [&] { check(dev.fill(z.storage(), T(-3), total * sizeof(T))); };
    auto verify = [&](auto fn) {
      check(z.read(dev, out.data(), total));
      for ( usize i = 0; i < total; ++i ) {
        usize batch = i / pitch, row = i % pitch / ld, col = i % pitch % ld;
        require_true(out[i] == (row < m && col < n ? fn(batch, row, col) : T(-3)));
      }
    };
    reset();
    check(b::ger_batched(p, c, b::batch_view(a, count, 1, m, m, m + 1), right, 2));
    verify([&](usize i, usize r, usize j) { return T(-3 + 2 * u[i * (m + 1) + r] * v[i * t + j]); });
    auto product = [&]<bool ta, bool tb>() {
      b::batch_view A(a, count, ta ? k : m, ta ? m : k, (ta ? m : k) + 1);
      b::batch_view B(x, count, tb ? n : k, tb ? k : n, (tb ? k : n) + 2);
      reset();
      check(b::gemm_batched<ta, tb>(p, A, B, c, -2, 3));
      verify([&](usize i, usize r, usize j) {
        T sum{};
        for ( usize h = 0; h < k; ++h )
          sum += u[i * A.stride + (ta ? h * A.ld + r : r * A.ld + h)] * v[i * B.stride + (tb ? j * B.ld + h : h * B.ld + j)];
        return T(-2 * sum - 9);
      });
      check(b::gemm_batched<ta, tb>(p, A, B, c, 0, 0));
      verify([&](usize, usize, usize) { return T{}; });
    };
    product.template operator()<false, false>();
    product.template operator()<false, true>();
    product.template operator()<true, false>();
    product.template operator()<true, true>();
  }
  b::batch_view empty(a, 0, 1, 7), zero(a, 3, 1, 0), sq(a, 3, 4, 4), vec(x, 3, 1, 4), bad(x, 3, 1, 4, 4, 3);
  check(b::axpby_batched(p, empty, empty, 1, 1));
  check(b::dot_batched(p, zero, zero, z));
  check(z.read(dev, out.data(), 3));
  require_true(!out[0] && !out[1] && !out[2]);
  require_true(b::axpby_batched(p, vec, b::batch_view(x, 3, 1, 4, 4, 5), 1, 0) == cl::copy_overlap);
  require_true(b::axpby_batched(p, vec, empty, 1, 1) == cl::invalid_value);
  require_true(b::dot_batched(p, vec, vec, x) == cl::copy_overlap);
  require_true(b::dot_batched(p, bad, bad, z) == cl::invalid_value);
  require_true(b::ger_batched(p, sq, vec, b::batch_view(a, 3, 1, 4)) == cl::copy_overlap);
  require_true(b::ger_batched(p, sq, vec, zero) == cl::invalid_value);
  require_true(b::gemm_batched(p, sq, sq, sq) == cl::copy_overlap);
  require_true(b::gemm_batched(p, sq, vec, sq) == cl::invalid_value);
  sb::end_test_case();
}

void
large_batch(cl::device &dev)
{
  constexpr usize width = 128, count = b::max_count / width + 1, bytes = count * sizeof(float);
  if ( dev.info().limits.allocation_bytes < bytes || dev.info().limits.global_bytes < bytes * 2 ) return;
  sb::test_case("scalar batches beyond the one group per matrix limit");
  b::plan<float, width> p(dev);
  b::buffer<float> x, y;
  check(x.allocate(dev, count));
  check(y.allocate(dev, count));
  check(dev.fill(x.storage(), 3.f, bytes));
  check(dev.fill(y.storage(), __builtin_nanf(""), bytes));
  const float last = -4;
  check(x.write(dev, &last, 1, count - 1));
  b::batch_view a(x, count, 1, 1), out(y, count, 1, 1);
  check(b::gemm_batched(p, a, a, out, 2));
  constexpr usize chunk = 1 << 20;
  micron::vector<float> result(chunk, 0);
  for ( usize base = 0; base < count; base += chunk ) {
    check(y.read(dev, result.data(), chunk, base));
    bool valid = true;
    for ( usize j = 0; j < chunk; ++j ) valid &= result[j] == (base + j == count - 1 ? 32.f : 18.f);
    require_true(valid);
  }
  sb::end_test_case();
}

int
main()
{
  cl::device dev;
  open_device(dev);
  sweep<float, 128>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 32>(dev);
  large_batch(dev);
  return 1;
}
