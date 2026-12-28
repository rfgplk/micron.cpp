//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/gemm/gpu/gemm.hpp>

namespace
{
using micron::math::gemm::gpu::gemm;
using micron::math::matrix::gpu::view;

u32 seed = 0x7ae93683u;

u32
word()
{
  seed ^= seed << 13;
  seed ^= seed >> 17;
  return seed ^= seed << 5;
}

template<class T>
T
sample()
{
  return static_cast<T>(static_cast<i32>(word() % 41) - 20) / T(8);
}

template<bool A, bool B, class T, usize W>
void
product(gpu::plan<T, W> &p, usize m, usize n, usize k, usize pad, T alpha, T beta)
{
  auto &dev = p.device();
  gpu::buffer<T> x, y, z;
  view<T> a(x, A ? k : m, A ? m : k, (A ? m : k) + pad);
  view<T> b(y, B ? n : k, B ? k : n, (B ? k : n) + 2 * pad);
  view<T> c(z, m, n, n + 3 * pad);
  const usize count = m * c.ld + 3;
  micron::vector<T> u(a.size() + 1), v(b.size() + 1), w(count), output(count);
  const auto poison = static_cast<T>(__builtin_nan(""));
  for ( auto &t : u ) t = alpha == 0 ? poison : sample<T>();
  for ( auto &t : v ) t = alpha == 0 ? poison : sample<T>();
  for ( auto &t : w ) t = T(89);
  for ( usize i = 0; i < m; ++i )
    for ( usize j = 0; j < n; ++j ) w[i * c.ld + j] = beta == 0 ? poison : sample<T>();
  if ( a.size() ) {
    check(x.allocate(dev, a.size()));
    check(x.write(dev, u.data(), a.size()));
  }
  if ( b.size() ) {
    check(y.allocate(dev, b.size()));
    check(y.write(dev, v.data(), b.size()));
  }
  check(z.allocate(dev, count));
  check(z.write(dev, w.data(), count));
  const auto before = dev.stats();
  if ( i32 e = gemm<A, B>(p, a, b, c, alpha, beta) ) {
    char log[4096]{};
    if ( !p.build_log(log, sizeof(log)) ) sb::print(log);
    check(e);
  }
  require_true(dev.stats().allocations == before.allocations && dev.stats().uploaded_bytes == before.uploaded_bytes
               && dev.stats().downloaded_bytes == before.downloaded_bytes && dev.stats().blocking_calls == before.blocking_calls);
  require_true(dev.stats().dispatches - before.dispatches <= 1);
  if ( alpha != 0 && k ) require_true(dev.stats().dispatches == before.dispatches + 1);
  check(z.read(dev, output.data(), count));
  // NOTE: small dyadic operands keep every intermediate exact in both precisions
  for ( usize i = 0; i < m; ++i )
    for ( usize j = 0; j < n; ++j ) {
      T acc{};
      if ( alpha != 0 )
        for ( usize t = 0; t < k; ++t ) acc += u[A ? t * a.ld + i : i * a.ld + t] * v[B ? j * b.ld + t : t * b.ld + j];
      const usize off = i * c.ld + j;
      w[off] = alpha * acc + (beta == 0 ? T(0) : beta * w[off]);
    }
  for ( usize i = 0; i < count; ++i )
    if ( w[i] != output[i] ) {
      sb::print("gemm mismatch at ", i, " m ", m, " n ", n, " k ", k, " pad ", pad);
      require_true(false);
    }
}

template<bool A, bool B, class T, usize W>
void
shapes(gpu::plan<T, W> &p)
{
  product<A, B>(p, 1, 1, 1, 0, T(1), T(0));
  product<A, B>(p, 2, 3, 65539, 2, T(1), T(-0.5));
  product<A, B>(p, 64, 64, 64, 0, T(1), T(0));
  product<A, B>(p, 576, 512, 16, 3, T(0.5), T(-1));
  product<A, B>(p, 513, 521, 31, 1, T(-1), T(0.5));
  product<A, B>(p, 63, 65, 17, 3, T(-2), T(0.5));
  product<A, B>(p, 129, 127, 97, 5, T(0.25), T(1));
  product<A, B>(p, 65, 3, 33, 1, T(1), T(0));
  product<A, B>(p, 2, 70, 0, 2, T(1), T(-2));
  product<A, B>(p, 2, 70, 0, 0, T(1), T(0));
  product<A, B>(p, 3, 9, 7, 3, T(0), T(0));
  product<A, B>(p, 5, 7, 11, 0, T(0), T(1));
  product<A, B>(p, 19, 13, 9, 0, T(0), T(0.5));
  for ( usize i = 0; i < 16; ++i ) {
    const usize m = 1 + word() % 82, n = 1 + word() % 87, k = 1 + word() % 48, pad = word() % 5;
    product<A, B>(p, m, n, k, pad, T(-0.5), T(0.25));
  }
}

template<class T>
void
sweep(cl::device &dev)
{
  gpu::plan<T> p(dev);
  shapes<false, false>(p);
  shapes<true, false>(p);
  shapes<false, true>(p);
  shapes<true, true>(p);
}

void
invalid(cl::device &dev)
{
  gpu::plan<float> p(dev);
  gpu::buffer<float> x, y, z;
  check(x.allocate(dev, 16));
  check(y.allocate(dev, 16));
  check(z.allocate(dev, 16));
  const view<float> a(x, 4, 4), b(y, 4, 4), c(z, 4, 4);
  gpu::buffer<float> src, dst;
  check(src.allocate(dev, 16, cl::buffer_access::read_only));
  check(dst.allocate(dev, 16, cl::buffer_access::write_only));
  view input(src, 4, 4), output(dst, 4, 4);
  check(dev.fill(src.storage(), 3.f, 16 * sizeof(float)));
  check(gemm(p, input, input, output));
  float first{};
  check(dst.read(dev, &first, 1));
  require_true(first == 36.f);
  const auto before = dev.stats();
  require_true(gemm(p, output, input, c) == cl::invalid_operation);
  require_true(gemm(p, a, b, input) == cl::invalid_operation);
  require_true(gemm(p, a, b, output, 1, 1) == cl::invalid_operation);
  require_true(gemm(p, a, b, input, 0, 0) == cl::invalid_operation);
  check(gemm(p, { x, 0, 4 }, b, { z, 0, 4 }));
  check(gemm(p, a, { y, 4, 0 }, { z, 4, 0 }));
  require_true(gemm(p, a, b, a) == cl::copy_overlap && gemm(p, a, b, b) == cl::copy_overlap);
  require_true(gemm(p, a, b, { z, 4, 4, 5 }) == cl::invalid_value);
  require_true(gemm(p, { x, 4, 4, 3 }, b, c) == cl::invalid_value);
  require_true(gemm(p, { x, 4, 3 }, b, c) == cl::invalid_value);
  require_true(gemm<true>(p, { x, 4, 3 }, b, c) == cl::invalid_value);
  require_true(gemm<false, true>(p, a, { y, 3, 4 }, c) == cl::invalid_value);
  require_true(gemm(p, a, { y, 4, 4, gpu::max_count }, c) == cl::invalid_value);
  require_true(dev.stats().dispatches == before.dispatches && dev.stats().filled_bytes == before.filled_bytes);

  // NOTE: the two read only operands may share storage
  check(dev.fill(x.storage(), 3.0f, 16 * sizeof(float)));
  check(gemm(p, a, a, c));
  float values[16]{};
  check(z.read(dev, values, 16));
  for ( float v : values ) require_true(v == 36.0f);
}
}      // namespace

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("gemm shape checks padded rows zero scalars and all transpose forms");
  invalid(dev);
  sweep<float>(dev);
  if ( dev.info().limits.fp64 ) sweep<double>(dev);
  gpu::plan<float, 2> tiny(dev);
  product<true, false>(tiny, 19, 23, 11, 3, 1.0f, -1.0f);
  if ( dev.info().limits.group_size >= 256 && dev.info().limits.item_sizes[0] >= 256 ) {
    gpu::plan<float, 256> wide(dev);
    product<false, true>(wide, 131, 129, 73, 4, 0.5f, 1.0f);
  }
  sb::end_test_case();
  return 1;
}
