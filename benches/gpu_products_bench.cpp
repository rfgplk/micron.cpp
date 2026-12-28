//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/math/sparse/gpu/product.hpp>
namespace sp = micron::math::sparse;
namespace sg = sp::gpu;
using gpu_math::check;

int
main()
{
  return gpu_math::benchmark([](micron::cl::device &dev) {
    sg::plan<float> p(dev);
    constexpr usize sizes[] = { 128, 1024, 4096 }, degrees[] = { 4, 16 };
    for ( usize n : sizes )
      for ( usize degree : degrees ) {
        sp::csc<float> a(n, n);
        u32 seed = 0x8feb6781;
        for ( usize j = 0; j < n; ++j ) {
          for ( usize k = 0; k < degree; ++k ) {
            seed = 1664525u * seed + 1013904223u;
            a.inner.push_back((seed >> 8) % n);
            a.values.push_back(float(k + 1));
          }
          a.outer[j + 1] = a.nnz();
        }
        sg::device_csc<float> x, z;
        sg::buffer<float> u, v;
        check(u.allocate(dev, n * 16));
        check(v.allocate(dev, n * 16));
        check(dev.fill(u.storage(), 1.f, n * 16 * sizeof(float)));
        gpu_math::suite bench{ dev, "f32", n, n, degree };
        bench.run("csc_upload", a.nnz(), [&] { return x.upload(p, a); });
        bench.run("csc_spmv_transposed", 2 * a.nnz(), [&] { return sg::spmv_transposed(p, x, u, v); });
        bench.run("csc_spmv", 2 * a.nnz(), [&] { return sg::spmv(p, x, u, v); });
        bench.run("csc_spmm16", 32 * a.nnz(), [&] { return sg::spmm(p, x, sg::view(u, n, 16), sg::view(v, n, 16)); });
        bench.run("spgemm", 2 * n * degree * degree, [&] {
          if ( i32 e = sg::spgemm(p, x, x, z) ) return e;
          return dev.finish();
        });
        sp::csc<float> result;
        bench.run("csc_download", z.nnz(), [&] { return z.download(p, result); });
      }
  });
}
