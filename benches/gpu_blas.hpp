//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "gpu_math.hpp"
#include <micron/math/blas/gpu/blas.hpp>
#include <micron/math/blas/level1.hpp>
#include <micron/math/blas/level2.hpp>

namespace gpu_math::__blas
{
namespace b = micron::math::blas::gpu;
namespace cpu = micron::math::blas::level1;

inline void
vectors(b::plan<float> &p, usize n)
{
  auto &dev = p.device();
  suite bench{ dev, "f32", n, 1, 1 };
  micron::vector<float> u(n), v(n);
  for ( usize i = 0; i < n; ++i ) {
    u[i] = static_cast<float>(static_cast<i32>(i % 17) - 8) / 8.0f;
    v[i] = static_cast<float>(static_cast<i32>(i % 13) - 6) / 8.0f;
  }
  b::buffer<float> x, y;
  check(x.allocate(dev, n));
  check(y.allocate(dev, n));
  check(x.write(dev, u.data(), n));
  check(y.write(dev, v.data(), n));
  float result{};
  bench.run("cpu.blas.dot", 2 * n, [&] {
    result = cpu::dot(u.begin(), u.end(), v.begin());
    asm volatile("" : : "m"(result) : "memory");
    return 0;
  });
  bench.run("cpu.blas.asum", n, [&] {
    result = cpu::asum(u.begin(), u.end());
    asm volatile("" : : "m"(result) : "memory");
    return 0;
  });
  bench.run("cpu.blas.nrm2", 2 * n, [&] {
    result = cpu::nrm2(u.begin(), u.end());
    asm volatile("" : : "m"(result) : "memory");
    return 0;
  });
  bench.run("cpu.blas.scal", n, [&] {
    cpu::scal(-1.0f, v.begin(), v.end());
    asm volatile("" : : "r"(v.data()) : "memory");
    return 0;
  });
  bench.run("cpu.blas.axpy", 2 * n, [&] {
    cpu::axpy(0.5f, u.begin(), u.end(), v.begin());
    asm volatile("" : : "r"(v.data()) : "memory");
    return 0;
  });
  bench.run("cpu.blas.axpby", 3 * n, [&] {
    cpu::axpby(-0.5f, u.begin(), u.end(), 0.25f, v.begin());
    asm volatile("" : : "r"(v.data()) : "memory");
    return 0;
  });
  bench.run("blas.dot", 2 * n, [&] { return b::dot(p, x, y, n, result); });
  bench.run("blas.asum", n, [&] { return b::asum(p, x, n, result); });
  bench.run("blas.nrm2", 2 * n, [&] { return b::nrm2(p, x, n, result); });
  bench.run("blas.scal", n, [&] { return b::scal(p, y, n, -1); });
  bench.run("blas.axpy", 2 * n, [&] { return b::axpy(p, x, y, n, 0.5f); });
  bench.run("blas.axpby", 3 * n, [&] { return b::axpby(p, x, y, n, -0.5f, 0.25f); });
}

inline void
matrix(b::plan<float> &p, usize m, usize n, usize pad)
{
  auto &dev = p.device();
  suite bench{ dev, "f32", m, n, 1 };
  const usize ld = n + pad, side = m > n ? m : n;
  const u64 ops = u64{ 2 } * m * n;
  micron::vector<float> u(side, 0.25f), v(side, 0.5f), a(m * ld);
  for ( usize i = 0; i < m * ld; ++i ) a[i] = static_cast<float>(static_cast<i32>(i % 29) - 14) / 16.0f;
  b::buffer<float> x, y, z;
  check(x.allocate(dev, side));
  check(y.allocate(dev, side));
  check(z.allocate(dev, m * ld));
  check(x.write(dev, u.data(), side));
  check(y.write(dev, v.data(), side));
  check(z.write(dev, a.data(), m * ld));
  const b::view mat(z, m, n, ld);
  auto host = [&](bool transpose) {
    micron::math::blas::level2::gemv_row(transpose, m, n, 1.0f, a.data(), ld, u.data(), 1, 0.0f, v.data(), 1);
    asm volatile("" : : "r"(v.data()) : "memory");
    return 0;
  };
  bench.run("cpu.blas.gemv", ops, [&] { return host(false); });
  bench.run("cpu.blas.gemv_t", ops, [&] { return host(true); });
  bench.run("blas.gemv", ops, [&] { return b::gemv(p, mat, x, y); });
  bench.run("blas.gemv_t", ops, [&] { return b::gemv<true>(p, mat, x, y); });
  bench.run("blas.gemv_axpby", ops + 3 * m, [&] { return b::gemv(p, mat, x, y, 0.5f, 0.25f); });
  bench.run("blas.gemv_scale", m, [&] { return b::gemv(p, mat, x, y, 0, 0.75f); });
  bench.run("blas.gemv_zero", 0, [&] { return b::gemv(p, mat, x, y, 0, 0); });
  check(y.write(dev, v.data(), side));
  bench.run("cpu.blas.ger", ops + m, [&] {
    micron::math::blas::level2::ger(0.25f, micron::math::quants::vec_view(u.data(), m), micron::math::quants::vec_view(v.data(), n),
                                    micron::math::matrix::row_view(a.data(), m, n, ld));
    asm volatile("" : : "r"(a.data()) : "memory");
    return 0;
  });
  bench.run("blas.ger", ops + m, [&] { return b::ger(p, mat, x, y, 0.25f); });
}
}      // namespace gpu_math::__blas

inline void
bench_blas(micron::cl::device &dev)
{
  micron::parallel::gpu::plan<float> p(dev);
  gpu_math::__blas::vectors(p, 4096);
  gpu_math::__blas::vectors(p, 262147);
  gpu_math::__blas::vectors(p, 4194304);
  gpu_math::__blas::matrix(p, 128, 128, 0);
  gpu_math::__blas::matrix(p, 8192, 31, 3);
  gpu_math::__blas::matrix(p, 3, 2049, 1);
  gpu_math::__blas::matrix(p, 1024, 1024, 0);
  gpu_math::__blas::matrix(p, 4096, 4096, 0);
}
