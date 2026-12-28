//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "gpu_math.hpp"
#include <micron/math/blas/level3.hpp>
#include <micron/math/gemm/gpu/gemm.hpp>
#include <micron/math/matrix/gpu/host.hpp>

namespace gpu_math::__gemm
{
inline void
shape(micron::parallel::gpu::plan<float> &p, usize m, usize n, usize k, usize pad)
{
  using micron::math::gemm::gpu::gemm;
  using micron::math::matrix::gpu::view;
  auto &dev = p.device();
  suite bench{ dev, "f32", m, n, k };
  const u64 ops = u64{ 2 } * m * n * k;
  const usize lda = k + pad, ldb = n + pad, ldc = n + pad;
  const usize sa = m * k + pad * (m > k ? m : k), sb = k * n + pad * (n > k ? n : k), sc = m * ldc;
  micron::parallel::gpu::buffer<float> x, y, z;
  micron::vector<float> a(sa), b(sb), c(sc, 0.0f);
  for ( usize i = 0; i < sa; ++i ) a[i] = static_cast<float>(static_cast<i32>(i % 17) - 8) / 8.0f;
  for ( usize i = 0; i < sb; ++i ) b[i] = static_cast<float>(static_cast<i32>(i % 13) - 6) / 8.0f;
  check(x.allocate(dev, sa));
  check(y.allocate(dev, sb));
  check(z.allocate(dev, sc));
  check(x.write(dev, a.data(), sa));
  check(y.write(dev, b.data(), sb));
  const view<float> A(x, m, k, lda), B(y, k, n, ldb), C(z, m, n, ldc), At(x, k, m, m + pad), Bt(y, n, k, k + pad);

  bench.run("cpu.gemm.nn", ops, [&] {
    micron::math::blas::level3::gemm_row(false, false, m, n, k, 1.0f, a.data(), lda, b.data(), ldb, 0.0f, c.data(), ldc);
    asm volatile("" : : "r"(c.data()) : "memory");
    return 0;
  });
  micron::math::matrix::gpu::workspace<float> ws(dev);
  micron::math::matrix::row_view<float> left(a.data(), m, k, lda), right(b.data(), k, n, ldb), out(c.data(), m, n, ldc);
  bench.run("host.gemm.nn", ops, [&] { return micron::math::matrix::gpu::matmul(ws, left, right, out); });
  bench.run("host.gemm.axpby", ops + 3 * m * n, [&] { return micron::math::matrix::gpu::matmul(ws, left, right, out, 0.5f, -0.25f); });
  bench.run("gemm.nn", ops, [&] { return gemm(p, A, B, C); });
  bench.run("gemm.nt", ops, [&] { return gemm<false, true>(p, A, Bt, C); });
  bench.run("gemm.tn", ops, [&] { return gemm<true, false>(p, At, B, C); });
  bench.run("gemm.tt", ops, [&] { return gemm<true, true>(p, At, Bt, C); });
  bench.run("gemm.axpby", ops + u64{ 3 } * m * n, [&] { return gemm(p, A, B, C, 0.5f, -0.25f); });
  bench.run("gemm.scale", u64(m) * n, [&] { return gemm(p, A, B, C, 0.0f, 0.5f); });
  bench.run("gemm.zero", 0, [&] { return gemm(p, A, B, C, 0.0f, 0.0f); });
}
}      // namespace gpu_math::__gemm

inline void
bench_gemm(micron::cl::device &dev)
{
  micron::parallel::gpu::plan<float> p(dev);
  gpu_math::__gemm::shape(p, 64, 64, 64, 0);
  gpu_math::__gemm::shape(p, 257, 193, 131, 3);
  gpu_math::__gemm::shape(p, 512, 512, 512, 0);
  gpu_math::__gemm::shape(p, 1024, 1024, 1024, 0);
}
