//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/math/blas/gpu/batched.hpp>

namespace b = micron::math::blas::gpu;

int
main()
{
  return gpu_math::benchmark([](micron::cl::device &dev) {
    using gpu_math::check;
    b::plan<float> p(dev);
    constexpr usize cap = 1 << 20;
    b::buffer<float> x, y, z;
    for ( auto *buf : { &x, &y, &z } ) {
      check(buf->allocate(dev, cap));
      check(dev.fill(buf->storage(), .125f, cap * sizeof(float)));
    }
    for ( usize n : { 1u, 2u, 3u, 7u, 8u, 16u, 32u, 64u, 128u, 256u } ) {
      const usize count = cap / (n * n);
      b::batch_view left(x, count, n, n), right(y, count, n, n), out(z, count, n, n);
      gpu_math::suite bench{ dev, "f32", count, n, n };
      const u64 work = 2 * count * n * n;
      bench.run("blas.gemm_batched", work * n, [&] { return b::gemm_batched(p, left, right, out); });
      bench.run("blas.gemm_batched.nt", work * n, [&] { return b::gemm_batched<false, true>(p, left, right, out); });
      bench.run("blas.gemm_batched.tn", work * n, [&] { return b::gemm_batched<true, false>(p, left, right, out); });
      bench.run("blas.gemm_batched.tt", work * n, [&] { return b::gemm_batched<true, true>(p, left, right, out); });
      bench.run("blas.ger_batched", work,
                [&] { return b::ger_batched(p, out, b::batch_view(x, count, 1, n), b::batch_view(y, count, 1, n)); });
    }
    for ( usize n : { 8u, 32u, 128u, 512u, 2048u, 8192u } ) {
      const usize count = cap / n;
      b::batch_view left(x, count, 1, n), right(y, count, 1, n);
      gpu_math::suite bench{ dev, "f32", count, 1, n };
      bench.run("blas.dot_batched", 2 * cap, [&] { return b::dot_batched(p, left, right, z); });
      bench.run("blas.axpby_batched", 3 * cap, [&] { return b::axpby_batched(p, left, right, .25f, .75f); });
    }
  });
}
