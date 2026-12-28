//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/sparse/gpu/product.hpp>

namespace sp = micron::math::sparse;
namespace sg = sp::gpu;

static_assert(!micron::is_copy_constructible_v<sg::device_csr<float>>);

static_assert(sg::__product::select<128>(4096, 1, 8192).items == 4096);
static_assert(sg::__product::select<128>(4096, 4, 4096 * 8).items == 4096 * 8);
static_assert(sg::__product::select<128>(4096, 1, 4096 * 64).items == 4096 * 32);
static_assert(sg::__product::select<128>(4096, 1, 4096 * 512).items == 4096 * 128);
static_assert(sg::__product::select<128>(1, gpu::max_count, 512).items == (gpu::max_count + 3) / 4);
static_assert(sg::__product::select<128>(4096, 7, 4096 * 8).items == 4096 * 2 * 8);
static_assert(sg::__product::select<128>(4096, 3, 4096 * 8).items == 4096 * 3 * 8);

template<class T, usize W>
void
products(cl::device &dev)
{
  sb::test_case("csr products with padded strides unsorted duplicates and uneven rows");
  gpu::plan<T, W> p(dev);
  sg::device_csr<T> matrix;
  gpu::buffer<T> x, y;
  constexpr usize max_size = 512 * 32;
  check(x.allocate(dev, max_size));
  check(y.allocate(dev, max_size));
  micron::vector<T> input(max_size, T{}), prior(max_size, T{}), result(max_size, T{});
  u32 state = 0x9ea70c3f;
  auto random = [&] { return state = 1664525u * state + 1013904223u; };
  auto sample = [&] { return T(static_cast<i32>((random() >> 24) % 17) - 8) / T(4); };
  constexpr usize degrees[] = { 0, 1, 7, 9, 36, 64, 129, 257, 513 };
  constexpr usize widths[] = { 1, 1, 2, 3, 4, 5, 6, 7, 8, 17, 20, 31 };
  for ( usize degree : degrees ) {
    const usize m = 127 + random() % 3, k = 257;
    sp::csr<T> a(m, k);
    for ( usize i = 0; i < m; ++i ) {
      const usize length = (i % 19 ? degree : 0) + (i == m - 1 ? 2 * degree : 0);
      for ( usize j = 0; j < length; ++j ) {
        a.inner.push_back(j % 4 ? static_cast<u32>(random() % k) : static_cast<u32>(k - 1));
        a.values.push_back(sample());
      }
      a.outer[i + 1] = static_cast<u32>(a.nnz());
    }
    const auto bytes = dev.stats().uploaded_bytes;
    check(matrix.upload(p, a));
    require_true(matrix.rows() == m && matrix.cols() == k && matrix.nnz() == a.nnz());
    require_true(dev.stats().uploaded_bytes - bytes == (degree ? (m + 1 + a.nnz()) * sizeof(u32) + a.nnz() * sizeof(T) : 0));
    const auto allocations = dev.stats().allocations;
    check(matrix.upload(p, a));
    require_true(dev.stats().allocations == allocations);

    bool packed = true;
    for ( usize n : widths ) {
      const usize ldx = packed ? n : n + 3, ldy = packed ? n : n + 5;
      for ( usize i = 0; i < k * ldx; ++i ) input[i] = sample();
      for ( usize i = 0; i <= m * ldy; ++i ) prior[i] = sample();
      for ( usize pass = 0; pass < 3; ++pass ) {
        const T alpha = pass == 2 ? T(0) : T(-1.5);
        const T beta = pass ? T(0.5) : T(0);
        const T poison = static_cast<T>(__builtin_nan(""));
        if ( !alpha )
          check(dev.fill(x.storage(), poison, k * ldx * sizeof(T)));
        else
          check(x.write(dev, input.data(), k * ldx));
        check(y.write(dev, prior.data(), m * ldy + 1));
        if ( !beta ) {
          for ( usize i = 0; i < m; ++i )
            for ( usize j = 0; j < n; ++j ) result[i * ldy + j] = poison;
          for ( usize i = 0; i < m; ++i )
            for ( usize j = n; j < ldy; ++j ) result[i * ldy + j] = prior[i * ldy + j];
          check(y.write(dev, result.data(), m * ldy));
        }
        const auto before = dev.stats();
        if ( packed )
          check(sg::spmv(p, matrix, x, y, alpha, beta));
        else
          check(sg::spmm(p, matrix, sg::view<T>{ x, k, n, ldx }, sg::view<T>{ y, m, n, ldy }, alpha, beta));
        require_true(dev.stats().allocations == before.allocations && dev.stats().uploaded_bytes == before.uploaded_bytes
                     && dev.stats().downloaded_bytes == before.downloaded_bytes && dev.stats().blocking_calls == before.blocking_calls);
        check(y.read(dev, result.data(), m * ldy + 1));
        for ( usize i = 0; i < m; ++i )
          for ( usize j = 0; j < ldy; ++j ) {
            T expected = prior[i * ldy + j];
            if ( j < n ) {
              T sum{};
              for ( usize t = a.outer[i]; t < a.outer[i + 1]; ++t ) sum += a.values[t] * input[a.inner[t] * ldx + j];
              expected = alpha * sum + beta * expected;
            }
            if ( result[i * ldy + j] != expected ) {
              sb::print("csr mismatch at row ", i, " col ", j, " degree ", degree, " width ", n, " pass ", pass);
              require_true(false);
            }
          }
        require_true(result[m * ldy] == prior[m * ldy]);
      }
      packed = false;
    }
  }
  sb::end_test_case();
}

void
invalid(cl::device &dev)
{
  sb::test_case("csr validation and zero extents");
  gpu::plan<float> p(dev);
  sg::device_csr<float> matrix;
  sp::csr<float> empty;
  gpu::buffer<float> x, y;
  require_true(sg::spmv(p, matrix, x, y) == cl::invalid_context);
  check(matrix.upload(p, empty));
  check(sg::spmv(p, matrix, x, y));
  sp::csr<float> a(3, 0);
  check(matrix.upload(p, a));
  check(y.allocate(dev, 6));
  check(dev.fill(y.storage(), 8.f, 6 * sizeof(float)));
  check(sg::spmv(p, matrix, x, y));
  float got[6]{};
  check(y.read(dev, got, 6));
  require_true(!got[0] && !got[1] && !got[2] && got[3] == 8);
  check(sg::spmm(p, matrix, sg::view<float>{ x, 0, 0 }, sg::view<float>{ y, 3, 0 }));
  a.cols = 3;
  a.inner.push_back(1u);
  a.values.push_back(2.f);
  a.outer[1] = a.outer[2] = a.outer[3] = 1;
  check(matrix.upload(p, a));
  const auto before = dev.stats();
  auto reject = [&] { require_true(matrix.upload(p, a) == cl::invalid_value); };
  a.outer[0] = 1;
  reject();
  a.outer[0] = 0;
  a.outer[2] = 0;
  reject();
  a.outer[2] = 1;
  a.outer[3] = 2;
  reject();
  a.outer[3] = 1;
  a.inner[0] = 3;
  reject();
  a.inner[0] = 1;
  a.rows = 4;
  reject();
  a.rows = 3;
  a.cols = gpu::max_count + 1;
  reject();
  a.cols = 3;
  a.values.push_back(1.f);
  reject();
  require_true(matrix.rows() == 3 && matrix.cols() == 3 && matrix.nnz() == 1);
  require_true(sg::spmv(p, matrix, x, y) == cl::invalid_value);
  require_true(sg::spmv(p, matrix, y, y) == cl::copy_overlap);
  const sg::view<float> v{ y, 3, 2 };
  require_true(sg::spmm(p, matrix, v, v) == cl::copy_overlap);
  require_true(sg::spmm(p, matrix, sg::view<float>{ x, 3, 2 }, v) == cl::invalid_value);
  require_true(sg::spmm(p, matrix, sg::view<float>{ y, 3, 2, 1 }, v) == cl::invalid_value);
  require_true(sg::spmm(p, matrix, v, sg::view<float>{ y, 3, 1 }) == cl::invalid_value);
  require_true(sg::spmm(p, matrix, v, sg::view<float>{ y, 4, 2 }) == cl::invalid_value);
  require_true(dev.stats().allocations == before.allocations && dev.stats().uploaded_bytes == before.uploaded_bytes
               && dev.stats().dispatches == before.dispatches);
  check(x.allocate(dev, 3));
  check(dev.fill(x.storage(), 4.f, 3 * sizeof(float)));
  check(sg::spmv(p, matrix, x, y));
  check(y.read(dev, got, 3));
  require_true(got[0] == 8 && got[1] == 0 && got[2] == 0);
  const auto dispatches = dev.stats().dispatches;
  check(sg::spmv(p, matrix, x, y, 0, 1));
  require_true(dev.stats().dispatches == dispatches);
  gpu::buffer<float> ro, wo;
  check(ro.allocate(dev, 3, cl::buffer_access::read_only));
  check(wo.allocate(dev, 3, cl::buffer_access::write_only));
  check(sg::spmv(p, matrix, x, wo));
  require_true(sg::spmv(p, matrix, wo, y) == cl::invalid_operation);
  require_true(sg::spmv(p, matrix, x, ro) == cl::invalid_operation);
  require_true(sg::spmv(p, matrix, x, wo, 1, -1) == cl::invalid_operation);
  check(sg::spmv(p, matrix, wo, ro, 0, 1));
  check(sg::spmv(p, matrix, wo, wo, 0, 0));
  require_true(sg::spmm(p, matrix, sg::view(x, 3, 1), sg::view(wo, 3, 1), 1, -1) == cl::invalid_operation);
  cl::device other;
  open_device(other);
  gpu::plan<float> other_plan(other);
  require_true(sg::spmv(other_plan, matrix, x, y) == cl::invalid_context);
  a.values.pop_back();
  check(matrix.upload(other_plan, a));
  require_true(sg::spmv(p, matrix, x, y) == cl::invalid_context);
  check(matrix.upload(p, a));
  check(sg::spmv(p, matrix, x, y));
  check(y.read(dev, got, 3));
  require_true(got[0] == 8 && got[1] == 0 && got[2] == 0);
  matrix.reset();
  require_true(!matrix.rows() && !matrix.cols() && !matrix.nnz());
  require_true(sg::spmv(p, matrix, x, y) == cl::invalid_context);
  sb::end_test_case();
}

int
main()
{
  cl::device dev;
  open_device(dev);
  invalid(dev);
  products<float, 128>(dev);
  products<float, 4>(dev);
  if ( dev.info().limits.fp64 ) products<double, 64>(dev);
  return 1;
}
