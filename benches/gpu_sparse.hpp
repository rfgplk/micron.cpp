//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "gpu_math.hpp"
#include <micron/math/sparse/gpu/product.hpp>
#include <micron/math/sparse/product.hpp>

namespace gpu_math::__sparse
{
inline void
shape(micron::parallel::gpu::plan<float> &p, usize m, usize n, usize k, usize degree, usize padding = 0)
{
  namespace sparse = micron::math::sparse;
  namespace sg = sparse::gpu;
  auto &dev = p.device();
  sparse::csr<float> host(m, k);
  host.inner.reserve(m * degree);
  host.values.reserve(m * degree);
  u32 state = 0x632ab197;
  for ( usize i = 0; i < m; ++i ) {
    for ( usize j = 0; j < degree; ++j ) {
      state = 1664525u * state + 1013904223u;
      host.inner.push_back(static_cast<u32>((state >> 8) % k));
      host.values.push_back(static_cast<float>(static_cast<i32>(state >> 24) - 128) / 128.f);
    }
    host.outer[i + 1] = static_cast<u32>(host.nnz());
  }
  sg::device_csr<float> a;
  sg::buffer<float> x, y;
  const usize ld = n + padding;
  check(x.allocate(dev, k * ld));
  check(y.allocate(dev, m * ld));
  check(dev.fill(x.storage(), 0.25f, k * ld * sizeof(float)));
  check(dev.finish());

  const u64 ops = u64{ 2 } * host.nnz();
  suite mv{ dev, "f32", m, 1, k }, mm{ dev, "f32", m, n, k };
  micron::math::dynvec<float> cpu_x(k, 0.25f), cpu_y(m, 0.f);
  mv.run("cpu.sparse.spmv", ops, [&] {
    sparse::spmv(1.f, host, cpu_x, 0.f, cpu_y);
    asm volatile("" : : "r"(cpu_y.data()) : "memory");
    return 0;
  });
  mv.run("sparse.upload", 0, [&] { return a.upload(p, host); });
  mv.run("sparse.spmv", ops, [&] { return sg::spmv(p, a, x, y); });
  mv.run("sparse.spmv.axpby", ops + 3 * m, [&] { return sg::spmv(p, a, x, y, 0.5f, -0.25f); });
  mv.run("sparse.spmv.roundtrip", ops, [&] {
    if ( i32 e = x.write(dev, cpu_x.data(), k) ) return e;
    if ( i32 e = sg::spmv(p, a, x, y) ) return e;
    return y.read(dev, cpu_y.data(), m);
  });

  if ( host.nnz() * n <= 4194304 ) {
    auto csc = sparse::to_csc(host);
    micron::math::dynmat<float> b(k, n, 0.25f), c(m, n, 0.f);
    mm.run("cpu.sparse.spmm.csc", ops * n, [&] {
      sparse::spmm(1.f, csc, b, 0.f, c);
      asm volatile("" : : "r"(c.data()) : "memory");
      return 0;
    });
  }
  const sg::view<float> b(x, k, n, ld), c(y, m, n, ld);
  mm.run("sparse.spmm", ops * n, [&] { return sg::spmm(p, a, b, c); });
  mm.run("sparse.spmm.axpby", ops * n + 3 * m * n, [&] { return sg::spmm(p, a, b, c, 0.5f, -0.25f); });
  mm.run("sparse.spmm.scale", m * n, [&] { return sg::spmm(p, a, b, c, 0.f, 0.25f); });
  mm.run("sparse.spmm.zero", 0, [&] { return sg::spmm(p, a, b, c, 0.f, 0.f); });
}
}      // namespace gpu_math::__sparse

inline void
bench_sparse(micron::cl::device &dev)
{
  micron::parallel::gpu::plan<float> p(dev);
  gpu_math::__sparse::shape(p, 257, 7, 131, 4, 3);
  gpu_math::__sparse::shape(p, 65536, 16, 4096, 4);
  gpu_math::__sparse::shape(p, 16384, 8, 4096, 16);
  gpu_math::__sparse::shape(p, 8193, 31, 4096, 64, 2);
  gpu_math::__sparse::shape(p, 32768, 32, 8192, 64);
  gpu_math::__sparse::shape(p, 8192, 4, 4096, 256);
}
