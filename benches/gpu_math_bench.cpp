//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_blas.hpp"
#include "gpu_gemm.hpp"
#include "gpu_sparse.hpp"
#include <micron/math/linalg/gpu/ops.hpp>
#include <micron/math/matrix/gpu/host.hpp>

namespace gpu_math
{
namespace mx = micron::math::matrix::gpu;
namespace la = micron::math::linalg::gpu;

void
dense(micron::cl::device &dev, usize m, usize n, usize pad)
{
  const usize ld = n + pad, count = m * ld;
  const u64 ops = m * n;
  mx::workspace<float> ws(dev);
  mx::plan<float> p(dev);
  mx::buffer<float> x, y, z;
  auto a = micron::math::dynmat<float>::with_ld(m, n, ld);
  auto b = micron::math::dynmat<float>::with_ld(m, n, ld);
  auto c = micron::math::dynmat<float>::with_ld(m, n, ld);
  micron::math::dynmat<float> t(n, m, 0.f);
  for ( usize i = 0; i < count; ++i ) {
    a[i] = float(i32(i % 97) - 48) / 64;
    b[i] = float((i % 11) + 1) / 16;
    c[i] = 0;
  }
  check(x.allocate(dev, count));
  check(y.allocate(dev, count));
  check(z.allocate(dev, count));
  check(x.write(dev, a.data(), count));
  check(y.write(dev, b.data(), count));
  const mx::view left(x, m, n, ld), right(y, m, n, ld), out(z, m, n, ld), tr(z, n, m);
  suite bench{ dev, "f32", m, n, 1 };
  bench.run("cpu.matrix.transpose", 0, [&] {
    for ( usize i = 0; i < m; ++i )
      for ( usize j = 0; j < n; ++j ) t.at(j, i) = a.at(i, j);
    asm volatile("" : : "r"(t.data()) : "memory");
    return 0;
  });
  bench.run("cpu.matrix.hadamard", ops, [&] {
    for ( usize i = 0; i < m; ++i )
      for ( usize j = 0; j < n; ++j ) c.at(i, j) = a.at(i, j) * b.at(i, j);
    asm volatile("" : : "r"(c.data()) : "memory");
    return 0;
  });
  bench.run("matrix.transpose", 0, [&] { return mx::transpose(p, left, tr); });
  bench.run("host.matrix.transpose", 0, [&] { return mx::transpose(ws, a, t); });
  bench.run("matrix.add", ops, [&] { return mx::add(p, left, right, out); });
  bench.run("host.matrix.add", ops, [&] { return mx::add(ws, a, b, c); });
  bench.run("matrix.subtract", ops, [&] { return mx::subtract(p, left, right, out); });
  bench.run("host.matrix.subtract", ops, [&] { return mx::subtract(ws, a, b, c); });
  bench.run("matrix.hadamard", ops, [&] { return mx::hadamard(p, left, right, out); });
  bench.run("host.matrix.hadamard", ops, [&] { return mx::hadamard(ws, a, b, c); });
  bench.run("host.matrix.square", ops, [&] { return mx::hadamard(ws, a, a, c); });
  bench.run("linalg.lerp", 3 * count, [&] { return la::lerp(p, x, y, z, count, 0.375f); });
  bench.run("linalg.outer", ops, [&] { return la::outer(p, x, y, out); });
  bench.run("linalg.normalize", 3 * ops, [&] { return la::normalize(p, left, out); });
  bench.run("linalg.project", 5 * ops, [&] { return la::project(p, left, right, out); });
  bench.run("linalg.reflect", 4 * ops, [&] { return la::reflect(p, left, right, out); });
  auto batch = [&](const char *name, u64 work, auto fn) {
    bench.run(name, 16 * work, [&] {
      for ( usize i = 0; i < 16; ++i )
        if ( i32 e = fn() ) return e;
      return 0;
    });
  };
  batch("batch16.matrix.transpose", 0, [&] { return mx::transpose(p, left, tr); });
  batch("batch16.linalg.normalize", 3 * ops, [&] { return la::normalize(p, left, out); });
  batch("batch16.linalg.project", 5 * ops, [&] { return la::project(p, left, right, out); });
  batch("batch16.linalg.reflect", 4 * ops, [&] { return la::reflect(p, left, right, out); });
}
}      // namespace gpu_math

int
main()
{
  micron::cl::device dev;
  for ( u32 j = 0;; ++j ) {
    micron::cl::device_info info{};
    gpu_math::check(micron::cl::query_device(j, info));
    if ( !info.adapter.gpu || !info.compiler || !info.available || !info.supports_1_2() ) continue;
    gpu_math::check(dev.open(j));
    break;
  }
  gpu_math::println(R"({"device":")", dev.info().adapter.name.data(), R"(","driver":")", dev.info().driver.data(),
                    R"(","width":128,"samples":)", gpu_math::samples, ",");
  gpu_math::println(
      R"("columns":["operation","type","m","n","k","ops","first_ns","min_ns","median_ns","p90_ns","kernels","upload_bytes","download_bytes","copy_bytes","fill_bytes","allocations","blocking_calls"],"rows":[)");
  bench_blas(dev);
  bench_gemm(dev);
  bench_sparse(dev);
  gpu_math::dense(dev, 64, 64, 0);
  gpu_math::dense(dev, 257, 193, 3);
  gpu_math::dense(dev, 262144, 4, 0);
  gpu_math::dense(dev, 65536, 16, 0);
  gpu_math::dense(dev, 1024, 1024, 0);
  gpu_math::println("]}");
  return 0;
}
