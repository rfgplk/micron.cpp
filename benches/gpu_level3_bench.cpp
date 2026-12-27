//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/math/blas/gpu/level3.hpp>

namespace b = micron::math::blas::gpu;
namespace tags = micron::math::blas;

int
main()
{
  return gpu_math::benchmark([](micron::cl::device &dev) {
    using gpu_math::check;
    b::plan<float> p(dev);
    for ( usize n : { 32u, 128u, 257u, 512u, 1024u } ) {
      const usize count = n * n;
      micron::parallel::gpu::buffer<float> x, y, z;
      for ( auto *buf : { &x, &y, &z } ) check(buf->allocate(dev, count));
      micron::vector<float> a(count, 1.f / n);
      for ( usize i = 0; i < n; ++i ) a[i * n + i] = 1;
      check(x.write(dev, a.data(), count));
      check(y.write(dev, a.data(), count));
      b::view left(x, n, n), right(y, n, n), out(z, n, n);
      gpu_math::suite bench{ dev, "f32", n, n, n };
      auto reset = [&] { check(z.write(dev, a.data(), count)); };
      const u64 work = u64(n) * n * n;
      bench.run("blas.syrk", work + count, [&] { return b::syrk(p, left, out); });
      bench.run("blas.syr2k", 2 * (work + count), [&] { return b::syr2k(p, left, right, out); });
      bench.run("blas.symm", 2 * work, [&] { return b::symm(p, left, right, out); });
      bench.run("blas.trmm", work, [&] { return b::trmm(p, left, out); }, reset);
      bench.run("blas.trsm", work, [&] { return b::trsm(p, left, out); }, reset);
      using trans = tags::op::trans;
      using upper = tags::uplo::upper;
      using rhs = tags::side::right;
      using unit = tags::diag::unit;
      bench.run("blas.syrk.t.upper", work + count, [&] { return b::syrk<trans, upper>(p, left, out); });
      bench.run("blas.syr2k.t.upper", 2 * (work + count), [&] { return b::syr2k<trans, upper>(p, left, right, out); });
      bench.run("blas.symm.right.upper", 2 * work, [&] { return b::symm<rhs, upper>(p, left, right, out); });
      bench.run("blas.trmm.right.t.unit", work, [&] { return b::trmm<rhs, trans, upper, unit>(p, left, out); }, reset);
      bench.run("blas.trsm.right.t.unit", work, [&] { return b::trsm<rhs, trans, upper, unit>(p, left, out); }, reset);
    }
  });
}
