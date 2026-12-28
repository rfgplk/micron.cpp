//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/fft/gpu/convolution.hpp>

namespace fft = micron::math::fft;
namespace fft_gpu = fft::gpu;
using fft::convolution_mode;
using fft::direction;
using fft::normalization;
using micron::math::complex;

template<class T>
void
near(T got, double expected, double scale)
{
  double err = double(got) - expected;
  double tol = (sizeof(T) == 4 ? 0.000012 : 2e-12) * scale;
  if ( !(err >= -tol && err <= tol) ) {
    sb::print("fft discrepancy expected ", expected, " got ", got, " bound ", tol);
    require_true(false);
  }
}

template<class T, usize W>
void
transforms(cl::device &dev)
{
  sb::test_case("batched complex and packed real Fourier transforms vs direct DFT");
  constexpr usize batches = 3, cap = 128 * W * batches + 1;
  using C = complex<T>;
  fft_gpu::workspace<T, W> ws(dev);
  fft_gpu::buffer<C> a, b;
  fft_gpu::buffer<T> r;
  check(a.allocate(dev, cap));
  check(b.allocate(dev, cap));
  check(r.allocate(dev, cap));
  micron::vector<C> input(cap), actual(cap);
  micron::vector<T> real(cap), back(cap);
  u32 state = 0x5bcf2913;
  auto gen = [&] {
    state = state * 1664525u + 1013904223u;
    return T(i32((state >> 16) % 31) - 15) / T(16);
  };
  for ( usize i = 0; i < cap; ++i ) {
    real[i] = gen();
    input[i] = C(real[i], gen());
  }
  const usize lengths[]
      = { 1, 2, 3, 4, 5, 6, 7, 8, 15, 16, 17, 31, 32, 63, 64, 127, 128, 255, 256, 512, 1009, 1024, 2048, 4096, 16 * W, 32 * W, 128 * W };
  for ( usize n : lengths ) {
    if ( n * batches >= cap ) continue;
    usize total = n * batches, bins = (n / 2 + 1) * batches;
    normalization norm = normalization::backward;
    for ( auto mode : { normalization::backward, normalization::ortho, normalization::forward, normalization::none } ) {
      if ( mode != normalization::backward && n != 8 && n != 17 && n != 16 * W ) continue;
      norm = mode;
      double factor = mode == normalization::ortho ? 1 / fft::__impl::__sqrt(double(n)) : mode == normalization::forward ? 1.0 / n : 1;
      auto verify = [&](bool packed) {
        const usize width = packed ? n / 2 + 1 : n;
        const double scale = 1 + factor * fft::__impl::__sqrt(double(n));
        for ( usize j = 0; j < batches; ++j ) {
          for ( usize k = 0; k < width; ++k ) {
            if ( n > 128 && k > 3 && k != n / 4 && k + 2 < width && k != width / 3 ) continue;
            complex<double> sum{};
            for ( usize i = 0; i < n; ++i ) {
              auto z = input[j * n + i];
              sum += complex<double>(z.real, packed ? 0 : z.imag) * fft::__impl::__root<double>(k * i, n);
            }
            near(actual[j * width + k].real, sum.real * factor, scale);
            near(actual[j * width + k].imag, sum.imag * factor, scale);
          }
        }
      };
      check(a.write(dev, input.data(), total + 1));
      check(b.write(dev, input.data(), total + 1));
      const bool alias = mode != normalization::backward;
      auto &target = alias ? a : b;
      auto before = dev.stats();
      check(fft_gpu::transform(ws, a, target, n, direction::forward, norm, batches));
      require_true(dev.stats().blocking_calls == before.blocking_calls);
      check(target.read(dev, actual.data(), total + 1));
      require_true(actual[total].real == input[total].real && actual[total].imag == input[total].imag);
      verify(false);
      check(fft_gpu::ifft(ws, target, target, n, norm, batches));
      check(target.read(dev, actual.data(), total + 1));
      double amp = norm == normalization::none ? n : 1;
      for ( usize j = 0; j < total; ++j ) {
        near(actual[j].real, input[j].real * amp, amp);
        near(actual[j].imag, input[j].imag * amp, amp);
      }
      check(b.write(dev, input.data(), bins + 1));
      check(r.write(dev, real.data(), total + 1));
      check(fft_gpu::rfft(ws, r, b, n, norm, batches));
      check(b.read(dev, actual.data(), bins + 1));
      require_true(actual[bins].real == input[bins].real && actual[bins].imag == input[bins].imag);
      verify(true);
      check(fft_gpu::irfft(ws, b, r, n, norm, batches));
      check(r.read(dev, back.data(), total + 1));
      for ( usize j = 0; j < total; ++j ) near(back[j], real[j] * amp, amp);
      require_true(back[total] == real[total]);
    }
  }
  constexpr T high = T(sizeof(T) == 4 ? 0x1p127 : 0x1p1023);
  const usize extreme[] = { 2, 3, 16 * W };
  for ( usize n : extreme ) {
    for ( usize i = 0; i < n; ++i ) input[i] = C(high, 0);
    check(a.write(dev, input.data(), n));
    check(fft_gpu::transform(ws, a, b, n, direction::forward, normalization::forward));
    check(b.read(dev, actual.data(), n));
    near(actual[0].real / high, 1, 1);
    for ( usize i = 1; i < n; ++i ) {
      near(actual[i].real / high, 0, 1);
      near(actual[i].imag / high, 0, 1);
    }
    check(fft_gpu::ifft(ws, a, a, n));
    check(a.read(dev, actual.data(), n));
    near(actual[0].real / high, 1, 1);
    check(dev.fill(r.storage(), high, n * sizeof(T)));
    check(fft_gpu::rfft(ws, r, b, n, normalization::forward));
    check(b.read(dev, actual.data(), 1));
    near(actual[0].real / high, 1, 1);
  }
  cl::api::cl_device_fp_config fp{};
  constexpr auto config = sizeof(T) == 4 ? cl::api::value::cl_device_single_fp_config : cl::api::value::cl_device_double_fp_config;
  check(cl::api::clGetDeviceInfo(dev.native_device(), config, sizeof(fp), &fp, nullptr));
  if ( fp & cl::api::value::cl_fp_denorm ) {
    constexpr T tiny = T(sizeof(T) == 4 ? 0x1p-149 : 0x1p-1074);
    for ( usize n : { 2u, 3u, unsigned(128 * W) } ) {
      for ( usize i = 0; i < n; ++i ) {
        input[i] = C(tiny, 0);
        input[i + n] = C(high, 0);
        input[i + 2 * n] = C(0, 0);
      }
      check(a.write(dev, input.data(), 3 * n));
      check(fft_gpu::transform(ws, a, a, n, direction::forward, normalization::forward, 3));
      check(a.read(dev, actual.data(), 3 * n));
      require_true(actual[0].real == tiny && !actual[2 * n].real);
      near(actual[n].real / high, 1, 1);
    }
  }
  fft_gpu::buffer<C> ro, wo;
  check(ro.allocate(dev, 2, cl::buffer_access::read_only));
  check(wo.allocate(dev, 2, cl::buffer_access::write_only));
  check(ro.write(dev, input.data(), 2));
  check(fft_gpu::transform(ws, ro, wo, 2, direction::forward, normalization::forward));
  require_true(fft_gpu::transform(ws, wo, b, 2) == cl::invalid_operation);
  require_true(fft_gpu::transform(ws, a, ro, 2) == cl::invalid_operation);
  require_true(ws.template execute<fft::domain::real_forward>(r, b, 2, direction::backward, normalization::none, 1) == cl::invalid_value);
  require_true(ws.template execute<fft::domain::real_backward>(b, r, 2, direction::forward, normalization::none, 1) == cl::invalid_value);
  require_true(ws.template execute<static_cast<fft::domain>(3)>(a, b, 2, direction::forward, normalization::none, 1) == cl::invalid_value);
  ws.reset();
  check(ws.prepare(3));
  require_true(ws.prepare(0) == cl::invalid_value);
  require_true(ws.prepare(gpu::max_count) == cl::invalid_value);
  require_true(fft_gpu::transform(ws, a, b, cap + 1) == cl::invalid_value);
  require_true(fft_gpu::transform(ws, a, b, 8, direction::forward, normalization::none, ~usize{}) == cl::invalid_value);
  require_true(fft_gpu::rfft(ws, r, b, cap + 1) == cl::invalid_value);
  check(fft_gpu::irfft(ws, a, r, 2, normalization::none, 0));
  require_true(fft_gpu::transform(ws, a, b, 16, static_cast<direction>(4)) == cl::invalid_value);
  require_true(fft_gpu::ifft(ws, a, b, 8, static_cast<normalization>(5)) == cl::invalid_value);
  require_true(fft_gpu::irfft(ws, b, r, cap + 1) == cl::invalid_value);
  sb::end_test_case();
}

template<class T>
void
convolution(cl::device &dev)
{
  sb::test_case("prepared real convolution and correlation vs direct summation");
  constexpr usize cap = 4097, batches = 2;
  micron::vector<T> x(cap), h(cap), result(cap);
  for ( usize i = 0; i < cap; ++i ) {
    x[i] = T(i32((i * 11) % 37) - 18) / 32;
    h[i] = T(i32((i * 17) % 19) - 9) / 16;
  }
  fft_gpu::convolution_plan<T> p(dev);
  gpu::buffer<T> a, b, k;
  check(a.allocate(dev, cap));
  check(b.allocate(dev, cap));
  check(k.allocate(dev, cap));
  check(k.write(dev, h.data(), cap));
  require_true(p.execute(a, b) == cl::invalid_operation);
  for ( auto mode : { convolution_mode::full, convolution_mode::same, convolution_mode::valid, convolution_mode::circular } ) {
    for ( bool reverse : { false, true } )
      for ( usize m : { 1, 4, 33, 66, 257 } ) {
        const usize n = m > 100 ? 1031 : 79;
        const bool circ = mode == convolution_mode::circular;
        const usize period = m == 66 ? 127 : m > 100 ? 2048 : 128;
        const usize len = circ ? period : mode == convolution_mode::same ? n : mode == convolution_mode::valid ? n - m + 1 : n + m - 1;
        const usize crop = mode == convolution_mode::valid ? m - 1 : mode == convolution_mode::same ? (m - 1) / 2 : 0;
        fft::convolution_descriptor d(n, m);
        d.mode = mode;
        d.correlation = reverse;
        if ( circ ) d.period.push_back(period);
        check(p.prepare(d, k));
        require_true(p.output_size() == len);
        require_true(p.execute(a, b, ~usize{}) == cl::invalid_value);
        check(p.execute(a, b, 0));
        check(a.write(dev, x.data(), cap));
        check(b.write(dev, x.data(), cap));
        auto &out = reverse ? a : b;
        auto before = dev.stats();
        check(p.execute(a, out, batches));
        require_true(dev.stats().blocking_calls == before.blocking_calls);
        check(out.read(dev, result.data(), len * batches + 1));
        require_true(result[len * batches] == x[len * batches]);
        for ( usize row = 0; row < batches; ++row )
          for ( usize i = 0; i < len; ++i ) {
            double sum = 0;
            for ( usize j = 0; j < m; ++j ) {
              const usize id = circ ? (reverse ? i + j : i + period - j) % period : i + crop - (reverse ? m - 1 - j : j);
              if ( id < n ) sum += double(x[row * n + id]) * h[j];
            }
            near(result[row * len + i], sum, fft::__impl::__sqrt(double(m)));
          }
      }
  }
  constexpr T high = T(sizeof(T) == 4 ? 0x1p127 : 0x1p1023);
  constexpr usize len = 96;
  constexpr T small = T(sizeof(T) == 4 ? 0x1p-96 : 0x1p-960);
  check(dev.fill(a.storage(), high, len * sizeof(T)));
  check(dev.fill(a.storage(), small, len * sizeof(T), len * sizeof(T)));
  check(dev.fill(k.storage(), T(0), 65 * sizeof(T)));
  h[0] = 1;
  check(k.write(dev, h.data(), 1));
  for ( usize taps : { 64, 65 } ) {
    fft::convolution_descriptor cfg(len, taps);
    check(p.prepare(cfg, k));
    check(p.execute(a, b, 2));
    check(b.read(dev, result.data(), 2 * p.output_size()));
    for ( usize i = 0; i < p.output_size(); ++i ) {
      near(result[i] / high, i < len ? 1 : 0, 1);
      near(result[p.output_size() + i] / small, i < len ? 1 : 0, 1);
    }
  }
  gpu::buffer<T> ro, wo;
  check(ro.allocate(dev, cap, cl::buffer_access::read_only));
  check(wo.allocate(dev, cap, cl::buffer_access::write_only));
  require_true(p.execute(a, ro) == cl::invalid_operation);
  require_true(p.execute(wo, b) == cl::invalid_operation);
  require_true(p.prepare(fft::convolution_descriptor(len, 65), wo) == cl::invalid_operation);
  p.reset();
  require_true(!p.output_size() && p.execute(a, b) == cl::invalid_operation);
  fft::convolution_descriptor d(2, 3);
  d.mode = convolution_mode::valid;
  require_true(p.prepare(d, k) == cl::invalid_value);
  d.mode = convolution_mode::circular;
  require_true(p.prepare(d, k) == cl::invalid_value);
  d.period.push_back(1);
  require_true(p.prepare(d, k) == cl::invalid_value);
  d.mode = convolution_mode::full;
  d.kernel_shape[0] = 0;
  check(p.prepare(d, k));
  require_true(!p.output_size());
  check(p.execute(a, b));
  sb::end_test_case();
}

void
reopen(cl::device &dev)
{
  fft_gpu::workspace<float> ws(dev);
  fft_gpu::convolution_plan<float> convolution(dev);
  gpu::buffer<float> k;
  fft::convolution_descriptor d(128, 65);
  check(k.allocate(dev, 65));
  check(dev.fill(k.storage(), 1.f, 65 * sizeof(float)));
  check(convolution.prepare(d, k));
  check(ws.prepare(3));
  dev.reset();
  open_device(dev);
  ws.work.reset();
  fft_gpu::buffer<complex<float>> a;
  check(a.allocate(dev, 8));
  complex<float> data[8]{};
  data[0].real = 1;
  for ( usize n : { 8, 3 } ) {
    check(a.write(dev, data, n));
    check(fft_gpu::transform(ws, a, a, n));
    complex<float> result[8]{};
    check(a.read(dev, result, n));
    for ( usize i = 0; i < n; ++i ) near(result[i].real, 1, 1);
  }
  convolution.reset();
  k.reset();
  check(k.allocate(dev, 65));
  check(dev.fill(k.storage(), 1.f, 65 * sizeof(float)));
  check(convolution.prepare(d, k));
}

int
main()
{
  cl::device dev;
  open_device(dev);
  reopen(dev);
  transforms<float, 128>(dev);
  transforms<float, 2>(dev);
  convolution<float>(dev);
  if ( dev.info().limits.fp64 ) {
    transforms<double, 64>(dev);
    convolution<double>(dev);
  }
  if constexpr ( !micron::is_same_v<f32, float> ) transforms<f32, 32>(dev);
  if constexpr ( !micron::is_same_v<f64, double> )
    if ( dev.info().limits.fp64 ) transforms<f64, 32>(dev);
  return 1;
}
