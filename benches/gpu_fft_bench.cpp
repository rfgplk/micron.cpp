//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "gpu_suite.hpp"
#include <micron/math/fft/gpu/convolution.hpp>

namespace fft = micron::math::fft;
using C = micron::math::complex<float>;

void
measure(micron::cl::device &dev, usize n, usize batches)
{
  using gpu_math::check;
  fft::gpu::workspace<float> ws(dev);
  fft::gpu::buffer<C> a, b;
  fft::gpu::buffer<float> x, y;
  const usize total = n * batches;
  micron::vector<float> r(total);
  micron::vector<C> z(total), out(total);
  for ( usize i = 0; i < total; ++i ) {
    r[i] = float(i % 33) / 64;
    z[i] = { r[i], float(i % 15) / 32 };
  }
  check(a.allocate(dev, total));
  check(b.allocate(dev, total));
  check(x.allocate(dev, total));
  check(y.allocate(dev, total));
  check(a.write(dev, z.data(), total));
  check(x.write(dev, r.data(), total));
  fft::descriptor<float> desc(n);
  desc.batches = batches;
  fft::plan<float> cpu(desc);
  fft::workspace<float> scratch(cpu);
  gpu_math::suite bench{ dev, "f32", batches, n, 1 };
  u64 ops = 0;
  if ( !(n & (n - 1)) )
    for ( usize len = n; len > 1; len /= 2 ) ops += 5 * total;
  bench.run("cpu.fft.transform", ops, [&] { return cpu.execute(z.data(), out.data(), scratch.view()) < 0 ? -1 : 0; });
  auto norm = fft::normalization::backward;
  bench.run("fft.transform", ops, [&] { return fft::gpu::transform(ws, a, b, n, fft::direction::forward, norm, batches); });
  bench.run("fft.ifft", ops, [&] { return fft::gpu::ifft(ws, b, a, n, norm, batches); });
  bench.run("fft.rfft", ops / 2, [&] { return fft::gpu::rfft(ws, x, b, n, norm, batches); });
  bench.run("fft.irfft", ops / 2, [&] { return fft::gpu::irfft(ws, b, y, n, norm, batches); });
  if ( n < 256 ) return;
  fft::gpu::convolution_plan<float> p(dev);
  for ( usize m : { 9, 63, 127, 255 } ) {
    fft::convolution_descriptor cfg(n, m);
    cfg.mode = fft::convolution_mode::same;
    gpu_math::suite cb{ dev, "f32", batches, n, m };
    if ( n == 1024 && m == 127 ) {
      fft::convolution_plan<float> host(cfg, r.data());
      fft::workspace<float> work(host);
      micron::vector<float> result(total);
      cb.run("cpu.fft.convolve", 0, [&] {
        for ( usize j = 0; j < batches; ++j )
          if ( host.execute(r.data() + j * n, result.data() + j * n, work.view()) < 0 ) return -1;
        return 0;
      });
    }
    cb.run("fft.prepare_convolution", 0, [&] { return p.prepare(cfg, x); });
    cb.run("fft.convolve", 0, [&] { return p.execute(x, y, batches); });
    cfg.correlation = true;
    check(p.prepare(cfg, x));
    cb.run("fft.correlate", 0, [&] { return p.execute(x, y, batches); });
    if ( m == 127 ) {
      cfg.mode = fft::convolution_mode::circular;
      cfg.period.push_back(n);
      check(p.prepare(cfg, x));
      cb.run("fft.circular_correlate", 0, [&] { return p.execute(x, y, batches); });
    }
  }
}

int
main()
{
  return gpu_math::benchmark([](auto &dev) {
    measure(dev, 32, 8192);
    measure(dev, 256, 1024);
    measure(dev, 1024, 256);
    measure(dev, 1009, 256);
    measure(dev, 16384, 16);
  });
}
