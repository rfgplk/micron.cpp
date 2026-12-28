//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/blas/gpu/batched.hpp>

namespace b = micron::math::blas::gpu;

constexpr micron::math::matrix::gpu::__chunks<2> longest(b::max_count);
static_assert(longest.blocks == 1u << 20 && longest.summaries == 512);
static_assert(longest.groups(longest.summaries) == 1);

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
  for ( usize step : { 4u, 5u } ) {
    b::batch_view source(a, 3, 1, 4, 4, step), target(x, 3, 1, 4, 4, step);
    for ( T alpha : { T(0), T(2) } )
      for ( T beta : { T(0), T(3) } ) {
        check(dev.fill(a.storage(), alpha ? T(4) : T(__builtin_nan("")), 15 * sizeof(T)));
        check(dev.fill(x.storage(), beta ? T(5) : T(__builtin_nan("")), 15 * sizeof(T)));
        check(b::axpby_batched(p, source, target, alpha, beta));
        check(x.read(dev, out.data(), 15));
        for ( usize j = 0; j < 15; ++j ) {
          if ( j < step * 3 && j % step < 4 )
            require_true(out[j] == alpha * T(4) + beta * T(5));
          else
            require_true(beta ? out[j] == T(5) : __builtin_isnan(out[j]));
        }
      }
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

template<usize width, usize k>
void
deep_products(cl::device &dev)
{
  constexpr usize bytes = k * sizeof(float);
  if ( dev.info().limits.allocation_bytes < bytes || dev.info().limits.global_bytes < bytes * 2 ) return;
  sb::test_case("long single precision contractions retain unit increments");
  sb::print("dense products K ", k, " width ", width);
  b::plan<float, width> p(dev);
  b::buffer<float> x, y;
  check(x.allocate(dev, k, cl::buffer_access::read_only));
  check(y.allocate(dev, 3, cl::buffer_access::write_only));
  check(dev.fill(x.storage(), 1.f, bytes));
  b::view row(x, 1, k), col(x, k, 1), result(y, 1, 1);
  b::batch_view in(x, 1, 1, k), out(y, 1, 1, 1);
  auto verify = [&](i32 status) {
    check(status);
    float v{};
    check(y.read(dev, &v, 1));
    require_true(v == float(k));
    check(dev.fill(y.storage(), __builtin_nanf(""), 3 * sizeof(float)));
  };
  verify(b::gemm(p, row, col, result));
  verify(b::gemv(p, row, x, y));
  verify(b::syrk(p, row, result));
  verify(b::syr2k(p, row, row, result, 0.5f));
  verify(b::dot_batched(p, in, in, y));
  verify(b::gemm_batched<false, true>(p, in, in, out));
  b::batch_view two(x, 2, 1, k / 2), padded(y, 2, 1, 1, 1, 2);
  check(b::gemm_batched<false, true>(p, two, two, padded));
  float vals[3]{};
  check(y.read(dev, vals, 3));
  require_true(vals[0] == float(k / 2) && __builtin_isnan(vals[1]) && vals[2] == vals[0]);
  require_true(b::gemm_batched<false, true>(p, two, two, padded, 1, 1) == cl::invalid_operation);
  sb::end_test_case();
}

void
deep_triangles(cl::device &dev)
{
  namespace op = micron::math::blas::op;
  namespace uplo = micron::math::blas::uplo;
  sb::test_case("split symmetric rank two updates preserve the omitted triangle and padding");
  constexpr usize n = 3, k = 65539, lda = k + 2, ldb = k + 5, ld = 5;
  constexpr float left[]{ 1, 2, -3 }, right[]{ -4, 3, 5 };
  b::plan<float, 32> p(dev);
  b::buffer<float> x, y, z;
  check(x.allocate(dev, n * lda, cl::buffer_access::read_only));
  check(y.allocate(dev, n * ldb, cl::buffer_access::read_only));
  check(z.allocate(dev, n * ld));
  micron::vector<float> a(n * lda, __builtin_nanf("")), other(n * ldb, __builtin_nanf(""));
  for ( usize i = 0; i < n; ++i )
    for ( usize j = 0; j < k; ++j ) {
      a[i * lda + j] = left[i];
      other[i * ldb + j] = right[i];
    }
  check(x.write(dev, a.data(), n * lda));
  check(y.write(dev, other.data(), n * ldb));
  b::view u(x, n, k, lda), v(y, n, k, ldb), out(z, n, n, ld);
  float initial[n * ld]{}, result[n * ld]{};
  for ( usize i = 0; i < n * ld; ++i ) initial[i] = float(i + 7);
  for ( bool upper : { false, true } ) {
    check(z.write(dev, initial, n * ld));
    check(upper ? b::syr2k<op::none, uplo::upper>(p, u, v, out, 0.5f, -0.5f) : b::syr2k(p, u, v, out, 0.5f, -0.5f));
    check(z.read(dev, result, n * ld));
    for ( usize i = 0; i < n; ++i )
      for ( usize j = 0; j < ld; ++j ) {
        float expected = initial[i * ld + j];
        if ( j < n && (upper ? i <= j : i >= j) ) expected = 0.5f * (float(k) * (left[i] * right[j] + right[i] * left[j]) - expected);
        require_true(result[i * ld + j] == expected);
      }
  }
  sb::end_test_case();
}

template<usize count>
void
large_batch(cl::device &dev)
{
  constexpr usize width = 128, bytes = count * sizeof(float);
  if ( dev.info().limits.allocation_bytes < bytes || dev.info().limits.global_bytes < bytes * 2 ) return;
  sb::test_case("scalar batches with one item per matrix");
  sb::print("scalar matrices ", count);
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
  constexpr usize chunk = count < (1u << 20) ? count : (1u << 20);
  micron::vector<float> result(chunk, 0);
  for ( usize base = 0; base < count; base += chunk ) {
    const usize length = count - base < chunk ? count - base : chunk;
    check(y.read(dev, result.data(), length, base));
    bool valid = true;
    for ( usize j = 0; j < length; ++j ) valid &= result[j] == (base + j == count - 1 ? 32.f : 18.f);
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
  large_batch<65537>(dev);
  deep_products<32, 131074>(dev);
  deep_triangles(dev);
  if ( is_cpu_device(dev) ) {
    large_batch<b::max_count / 128 + 1>(dev);
    deep_products<2, 1u << 25>(dev);
  }
  return 1;
}
