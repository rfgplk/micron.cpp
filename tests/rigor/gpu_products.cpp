//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/sparse/gpu/product.hpp>
#include <micron/math/sparse/product.hpp>
namespace sp = micron::math::sparse;
namespace sg = sp::gpu;

template<class T, usize W>
void
sweep(cl::device &dev)
{
  gpu::plan<T, W> p(dev);
  sg::device_csc<T> x, y, z;
  sp::csc<T> got;
  gpu::buffer<T> in, out;
  constexpr usize cap = 65536;
  check(in.allocate(dev, cap));
  check(out.allocate(dev, cap));
  micron::vector<T> host(cap), dst(cap), ref(cap);
  u32 seed = 0x9efe36b7;
  auto random = [&]() { return seed = 1664525u * seed + 1013904223u; };
  for ( usize i = 0; i < cap; ++i ) host[i] = T(i32(random() % 17) - 8);
  check(in.write(dev, host.data(), cap));
  auto generate = [&](usize m, usize n, usize degree) {
    sp::csc<T> a(m, n);
    for ( usize j = 0; j < n; ++j ) {
      usize len = m && degree ? random() % (degree + 1) : 0;
      for ( usize i = 0; i < len; ++i ) {
        a.inner.push_back(i % 3 ? random() % m : m - 1);
        a.values.push_back(T(i32(random() % 13) - 6));
      }
      a.outer[j + 1] = a.nnz();
    }
    return a;
  };
  require_true(z.download(p, got) == cl::invalid_context);
  constexpr usize sizes[] = { 0, 1, 31, 32, 33, 69, 355, 1027, 4103 };
  for ( usize m : sizes ) {
    usize n = m > 1024 ? 37 : 161, k = 193;
    auto a = generate(m, k, 12), b = generate(k, n, 9);
    check(x.upload(p, a));
    check(y.upload(p, b));
    require_true(sg::spgemm(p, x, y, x) == cl::copy_overlap);
    require_true(sg::spgemm(p, y, x, z) == cl::invalid_value);
    auto want = sp::spgemm(a, b);
    for ( u32 repeat = 0; repeat < 2; ++repeat ) {
      check(sg::spgemm(p, x, y, z));
      require_true(z.rows() == m && z.cols() == n && z.nnz() == want.nnz());
      check(z.download(p, got));
      for ( usize j = 0; j <= n; ++j ) require_true(got.outer[j] == want.outer[j]);
      for ( usize j = 0; j < want.nnz(); ++j ) require_true(got.inner[j] == want.inner[j] && got.values[j] == want.values[j]);
    }
    check(out.write(dev, host.data(), n));
    check(sg::spmv_transposed(p, z, in, out, 2, -1));
    check(out.read(dev, dst.data(), n));
    for ( usize j = 0; j < n; ++j ) {
      T sum = -host[j];
      for ( usize i = want.outer[j]; i < want.outer[j + 1]; ++i ) sum += 2 * host[want.inner[i]] * want.values[i];
      require_true(dst[j] == sum);
    }
    if ( !m ) continue;
    constexpr usize widths[] = { 1, 5 };
    for ( usize width : widths ) {
      for ( usize i = 0; i < m * width; ++i ) ref[i] = 0;
      for ( usize j = 0; j < n; ++j )
        for ( usize i = want.outer[j]; i < want.outer[j + 1]; ++i )
          for ( usize l = 0; l < width; ++l ) ref[want.inner[i] * width + l] += host[j * width + l] * want.values[i];
      if ( width == 1 )
        check(sg::spmv(p, z, in, out));
      else
        check(sg::spmm(p, z, sg::view(in, n, width), sg::view(out, m, width)));
      check(out.read(dev, dst.data(), m * width));
      for ( usize i = 0; i < m * width; ++i ) require_true(dst[i] == ref[i]);
    }
    if ( a.nnz() ) {
      a.inner[0] = m;
      require_true(x.upload(p, a) == cl::invalid_value);
    }
    b.outer[0] = 1;
    require_true(y.upload(p, b) == cl::invalid_value);
  }
  sp::csc<T> a(1, 1);
  a.outer[1] = 2;
  for ( usize i = 0; i < 2; ++i ) {
    a.inner.push_back(0);
    a.values.push_back(i ? T(1) : T(-1));
  }
  check(x.upload(p, a));
  check(sg::spgemm(p, x, x, z));
  check(z.download(p, got));
  require_true(got.nnz() == 1 && got.values[0] == 0);
  a.values[0] = a.values[1] = 0;
  check(y.upload(p, a));
  check(sg::spgemm(p, x, y, z));
  require_true(!z.nnz());
  sp::csc<T> empty(gpu::max_count, 1);
  check(x.upload(p, empty));
  auto before = dev.stats();
  check(sg::spmm(p, x, sg::view(in, 1, 0), sg::view(out, gpu::max_count, 0)));
  require_true(dev.stats().allocations == before.allocations && dev.stats().dispatches == before.dispatches);
  check(x.upload(p, a));
  before = dev.stats();
  check(sg::spmv(p, x, in, out, 0, 1));
  require_true(dev.stats().allocations == before.allocations && dev.stats().dispatches == before.dispatches);
  constexpr usize columns = 257;
  constexpr T big = T(sizeof(T) == 4 ? 0x1p25 : 0x1p54);
  check(dev.fill(in.storage(), T(1), columns * 4 * sizeof(T)));
  for ( usize rows : { 1, 2 } ) {
    sp::csc<T> ordered(rows, columns);
    for ( usize j = 0; j < columns; ++j ) {
      if ( j % 128 == 0 ) {
        for ( usize i = 0; i < rows; ++i ) {
          ordered.inner.push_back(i);
          ordered.values.push_back(j == 0 ? big : j == 128 ? T(1) : -big);
        }
        if ( rows == 2 && j == 256 ) {
          ordered.inner.push_back(1);
          ordered.values.push_back(T(7));
        }
      }
      ordered.outer[j + 1] = ordered.nnz();
    }
    for ( usize repeat = 0; repeat < 4; ++repeat ) {
      check(x.upload(p, ordered));
      check(sg::spmv(p, x, in, out));
      check(out.read(dev, dst.data(), rows));
      require_true(!dst[0] && (rows == 1 || dst[1] == T(7)));
      auto warm = dev.stats();
      check(sg::spmm(p, x, sg::view(in, columns, 4), sg::view(out, rows, 4)));
      require_true(dev.stats().allocations == warm.allocations && dev.stats().dispatches == warm.dispatches + 1);
      check(out.read(dev, dst.data(), rows * 4));
      for ( usize j = 0; j < 4; ++j ) require_true(!dst[j] && (rows == 1 || dst[4 + j] == T(7)));
    }
  }
  gpu::buffer<T> ro, wo;
  check(ro.allocate(dev, cap, cl::buffer_access::read_only));
  check(wo.allocate(dev, cap, cl::buffer_access::write_only));
  check(sg::spmv(p, x, in, wo));
  require_true(sg::spmv(p, x, wo, out) == cl::invalid_operation);
  require_true(sg::spmv(p, x, in, ro) == cl::invalid_operation);
  require_true(sg::spmv(p, x, in, wo, 1, 1) == cl::invalid_operation);
  require_true(sg::spmm(p, x, sg::view(in, columns, 4), sg::view(wo, 2, 4), 1, 2) == cl::invalid_operation);
  z.reset();
  require_true(z.download(p, got) == cl::invalid_context);
}

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("sparse products with unsorted duplicates and structural zeros");
  sweep<float, 128>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 64>(dev);
  return 1;
}
