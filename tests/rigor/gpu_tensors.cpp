//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/activation.hpp>
#include <micron/math/quants/gpu/tensors.hpp>
namespace q = micron::math::quants::gpu;
using q::batch_view;

template<class T, usize W>
void
sweep(cl::device &dev)
{
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> x, y, z;
  constexpr usize cap = 65536;
  micron::vector<T> host(cap), rhs(cap), out(cap);
  u32 seed = 0x5ca7a44d;
  for ( usize i = 0; i < cap; ++i ) {
    seed = 1664525u * seed + 1013904223u;
    host[i] = T(i32(seed % 128) - 64) / 16;
    rhs[i] = T(seed % 159 + 1) / 32;
  }
  check(q::softmax(p, x, z, 0));
  check(x.allocate(dev, cap));
  check(y.allocate(dev, cap));
  check(z.allocate(dev, cap));
  check(x.write(dev, host.data(), cap));
  check(y.write(dev, rhs.data(), cap));
  const usize sizes[] = { 1, 3, 7, W - 1, W, W + 1, 251, 1025 };
  for ( usize n : sizes ) {
    for ( usize pad = 0; pad < 2; ++pad ) {
      batch_view a(x, 3, 7, n, n + pad, 7 * (n + pad) + pad), b(y, 3, 7, n), c(z, 3, 7, n, n + 2 * pad, 7 * (n + 2 * pad) + 3 * pad);
      for ( usize op = 0; op < 10; ++op ) {
        auto near = [&](T v, double ref) {
          if ( !(__builtin_fabs(v - ref) < (sizeof(T) == 4 ? 1e-5 : 1e-11) * (1 + __builtin_fabs(ref))) ) {
            sb::print("tensor width ", n, " padding ", pad, " operation ", op, " got ", v, " expected ", ref);
            require_true(false);
          }
        };
        check(z.write(dev, rhs.data(), c.size() + 1));
        switch ( op ) {
        case 0:
          check(q::add(p, a, b, c));
          break;
        case 1:
          check(q::subtract(p, a, b, c));
          break;
        case 2:
          check(q::multiply(p, a, b, c));
          break;
        case 3:
          check(q::divide(p, a, b, c));
          break;
        case 4:
          check(q::softmax(p, a, c));
          break;
        case 5:
          check(q::log_softmax(p, a, c));
          break;
        case 6:
          check(q::layer_norm(p, a, c, T(0.125)));
          break;
        case 7:
          check(q::row_sum(p, a, z));
          break;
        case 8:
          check(q::row_mean(p, a, z));
          break;
        default:
          check(q::row_max(p, a, z));
        }
        check(z.read(dev, out.data(), c.size() + 1));
        for ( usize r = 0; r < 21; ++r ) {
          usize i = (r / 7) * a.stride + r % 7 * a.ld, o = (r / 7) * c.stride + r % 7 * c.ld;
          double sum{}, mx = host[i], ss{}, exp{};
          for ( usize j = 0; j < n; ++j ) {
            double u = host[i + j];
            sum += u;
            ss += u * u;
            if ( u > mx ) mx = u;
            exp += micron::math::mk::exp_ns::exp(u);
          }
          if ( op >= 7 ) {
            near(out[r], op == 7 ? sum : op == 8 ? sum / n : mx);
            continue;
          }
          for ( usize j = 0; j < n; ++j ) {
            double x0 = host[i + j], y0 = rhs[r * n + j], mu = sum / n;
            double ref = op == 0   ? x0 + y0
                         : op == 1 ? x0 - y0
                         : op == 2 ? x0 * y0
                         : op == 3 ? x0 / y0
                         : op == 4 ? micron::math::mk::exp_ns::exp(x0) / exp
                         : op == 5 ? x0 - micron::math::mk::log_ns::log(exp)
                                   : (x0 - mu) / micron::math::mkbits::sqrt_ns::sqrt(ss / n - mu * mu + 0.125);
            near(out[o + j], ref);
          }
          if ( pad ) require_true(out[o + n] == rhs[o + n]);
        }
        require_true(out[c.size()] == rhs[c.size()]);
      }
    }
  }
  if ( W == 2 && is_cpu_device(dev) ) {
    constexpr usize grid = q::__tensor::max_groups * 2;
    static_assert(grid + 2 <= cap);
    for ( usize n : { grid - 1, grid, grid + 1 } ) {
      check(z.write(dev, rhs.data(), n + 1));
      check(q::add(p, batch_view(x, 1, 1, n), batch_view(y, 1, 1, n), batch_view(z, 1, 1, n)));
      check(z.read(dev, out.data(), n + 1));
      for ( usize j = 0; j < n; ++j ) require_true(out[j] == host[j] + rhs[j]);
      require_true(out[n] == rhs[n]);
    }
  }
  batch_view a(x, 2, 2, 4);
  require_true(q::add(p, a, a, batch_view(x, 2, 2, 4, 5)) == cl::copy_overlap);
  require_true(q::row_sum(p, a, x) == cl::copy_overlap);
  require_true(q::softmax(p, a, batch_view(y, 1, 2, 4)) == cl::invalid_value);
  require_true(q::layer_norm(p, a, a, -1) == cl::invalid_value);
  require_true(!batch_view(x, 2, 2, 4, 3).valid());
  require_true(!batch_view(x, 2, 2, 4, 5, 8).valid());
  require_true(!batch_view(x, gpu::max_count, 2, 2).valid());
  require_true(!batch_view(x, 1, usize(-1), 2).valid());
  require_true(!batch_view(x, 2, 2, 2, 4, usize(-1)).valid());
  require_true(batch_view(x, 1, 2, cap).check(p) == cl::invalid_value);
  require_true(batch_view(x, 2, 2, 4, 5, 9).size() == 18);
  constexpr usize widths[] = { 2, 16, 18, 2 * W + 2 };
  for ( usize n : widths ) {
    constexpr T high = micron::numeric_limits<T>::max();
    for ( usize j = 0; j < n; ++j ) {
      host[j] = (j & 1) ? high : -high;
      host[n + j] = high;
    }
    check(x.write(dev, host.data(), 2 * n));
    check(q::row_mean(p, batch_view(x, 1, 2, n), z));
    check(z.read(dev, out.data(), 2));
    require_true(out[0] == 0 && __builtin_fabs(out[1] / high - 1) < 1e-6);
    check(q::layer_norm(p, batch_view(x, 1, 2, n), batch_view(x, 1, 2, n)));
    check(x.read(dev, out.data(), 2 * n));
    for ( usize j = 0; j < n; ++j ) {
      if ( out[n + j] != 0 || !(__builtin_fabs(out[j] - ((j & 1) ? 1 : -1)) < 1e-6) )
        sb::print("large values width ", n, " result ", out[j], " constant ", out[n + j]);
      require_true(__builtin_fabs(out[j] - ((j & 1) ? 1 : -1)) < 1e-6);
      require_true(out[n + j] == 0);
    }
  }
  constexpr usize adjacent[] = { 3, 18, 3 * W };
  constexpr T base = T(sizeof(T) == 4 ? 0x1.8p23 : 0x1.8p52);
  for ( usize n : adjacent ) {
    for ( usize i = 0; i < n; ++i ) host[i] = (base - 2) + T(i % 3);
    check(x.write(dev, host.data(), n));
    batch_view row(x, 1, 1, n);
    check(q::layer_norm(p, row, row, T(0)));
    check(x.read(dev, out.data(), n));
    for ( usize i = 0; i < n; ++i ) require_true(__builtin_fabs(out[i] - (i32(i % 3) - 1) * 1.224744871391589) < 1e-6);
  }
  constexpr usize special[] = { 3, 17, 129, 64 * W + 1 };
  constexpr T inf = T(__builtin_inf());
  for ( usize n : special ) {
    batch_view row(x, 1, 1, n), dst(z, 1, 1, n);
    for ( usize i = 0; i < n; ++i ) host[i] = -inf;
    check(x.write(dev, host.data(), n));
    check(q::softmax(p, row, dst));
    check(z.read(dev, out.data(), n));
    for ( usize i = 0; i < n; ++i ) require_true(out[i] == 0);
    check(q::log_softmax(p, row, dst));
    check(z.read(dev, out.data(), n));
    for ( usize i = 0; i < n; ++i ) require_true(out[i] == -inf);
    host[0] = host[1] = inf;
    host[2] = 0;
    check(x.write(dev, host.data(), n));
    check(q::softmax(p, row, dst));
    check(z.read(dev, out.data(), n));
    for ( usize i = 0; i < n; ++i ) require_true(out[i] == (i < 2 ? T(0.5) : T(0)));
    host[0] = T(__builtin_nan(""));
    host[1] = -inf;
    check(x.write(dev, host.data(), n));
    check(q::row_max(p, row, z));
    check(z.read(dev, out.data(), 1));
    require_true(__builtin_isnan(out[0]));
    check(q::softmax(p, row, dst));
    check(z.read(dev, out.data(), n));
    for ( usize i = 0; i < n; ++i ) require_true(__builtin_isnan(out[i]));
    check(q::log_softmax(p, row, dst));
    check(z.read(dev, out.data(), n));
    for ( usize i = 0; i < n; ++i ) require_true(__builtin_isnan(out[i]));
  }
  gpu::buffer<T> ro, wo;
  check(ro.allocate(dev, 1, cl::buffer_access::read_only));
  check(wo.allocate(dev, 1, cl::buffer_access::write_only));
  require_true(q::softmax(p, x, ro, 1) == cl::invalid_operation);
  require_true(q::add(p, batch_view(x, 1, 1, 1), batch_view(wo, 1, 1, 1), batch_view(z, 1, 1, 1)) == cl::invalid_operation);
  const usize flat = W == 2 && !is_cpu_device(dev) ? 4097 : cap - 1;
  double denominator{};
  for ( usize j = 0; j < flat; ++j ) {
    host[j] = j % 17 ? T(i32((j * 37) % 201) - 100) / 8 : T(-__builtin_inf());
    denominator += micron::math::mk::exp_ns::exp(double(host[j]));
  }
  check(x.write(dev, host.data(), flat));
  check(q::softmax(p, x, x, flat));
  check(x.read(dev, out.data(), flat));
  for ( usize j = 0; j < flat; ++j ) {
    const double expected = micron::math::mk::exp_ns::exp(double(host[j])) / denominator;
    require_true(__builtin_fabs(out[j] - expected) < (sizeof(T) == 4 ? 1e-8 : 1e-15));
  }
  T huge[] = { 10000, 10000, -10000, -10000 };
  check(x.write(dev, huge, 4));
  check(q::softmax(p, x, x, 4));
  check(x.read(dev, huge, 4));
  require_true(huge[0] == T(0.5) && huge[1] == T(0.5) && !huge[2] && !huge[3]);
  check(q::layer_norm(p, batch_view(x, 1, 2, 2), batch_view(x, 1, 2, 2)));
  check(x.read(dev, huge, 4));
  for ( T v : huge ) require_true(!v);
}

void
long_rows(cl::device &dev)
{
  const usize width = 2 + (is_cpu_device(dev) ? 1 << 20 : 4096), stride = width + 1;
  const double denominator = 2 + (width - 2) * micron::math::mk::exp_ns::exp(-17.0);
  gpu::plan<float, 2> p(dev);
  gpu::buffer<float> x, y;
  check(x.allocate(dev, stride * 2));
  check(y.allocate(dev, stride * 2));
  micron::vector<float> vals(stride * 2);
  for ( usize j = 0; j < stride * 2; ++j ) vals[j] = j % stride < 2 ? 0 : -17;
  check(x.write(dev, vals.data(), stride * 2));
  check(dev.fill(y.storage(), 42.f, 2 * stride * sizeof(float)));
  for ( usize count = 1; count <= 2; ++count ) {
    batch_view src(x, count, 1, width, stride), dst(y, count, 1, width, stride);
    check(q::softmax(p, src, dst));
    check(y.read(dev, vals.data(), count * stride));
    for ( usize r = 0; r < count; ++r ) require_true(vals[(r + 1) * stride - 1] == 42);
    for ( usize r = 0; r < count; ++r ) {
      double sum = 0;
      for ( usize j = 0; j < width; ++j ) sum += vals[r * stride + j];
      require_true(__builtin_fabs(sum - 1) < 1e-6 && __builtin_fabs(vals[r * stride] - 1 / denominator) < 1e-6);
    }
    check(q::log_softmax(p, src, dst));
    check(y.read(dev, vals.data(), count * stride));
    for ( usize r = 0; r < count; ++r ) require_true(vals[(r + 1) * stride - 1] == 42);
    for ( usize r = 0; r < count; ++r ) require_true(__builtin_fabs(vals[r * stride] + micron::math::mk::log_ns::log(denominator)) < 1e-6);
  }
}

void
partition_boundaries(cl::device &dev)
{
  gpu::plan<float, 2> p(dev);
  gpu::buffer<float> x, y;
  const bool cpu = is_cpu_device(dev);
  const usize widths[] = { 1024, 1025, 1152, 16384, 16385 };
  constexpr usize cap = 4 * (16385 + 2);
  constexpr float high = micron::numeric_limits<float>::max(), inf = __builtin_inff();
  micron::vector<float> vals(cap);
  check(x.allocate(dev, cap));
  check(y.allocate(dev, cap));
  for ( usize width : widths ) {
    if ( !cpu && width > 1152 ) continue;
    const usize pitch = width + 1, stride = pitch * 2 + 1;
    const usize offsets[] = { 0, pitch, stride, stride + pitch };
    batch_view rows(x, 2, 2, width, pitch, stride), dst(y, 2, 2, width, pitch, stride);
    for ( usize j = 0; j < width; ++j ) {
      const float sign = j == (width & ~usize(1)) ? 0 : (j & 1) ? 1 : -1;
      vals[j] = sign;
      vals[pitch + j] = sign * high;
      vals[stride + j] = high;
      vals[stride + pitch + j] = j == 0 ? 0 : j + 1 == width ? __builtin_nanf("") : -inf;
    }
    for ( usize start : offsets ) vals[start + width] = 1234;
    check(x.write(dev, vals.data(), rows.size() + 1));
    check(q::row_sum(p, rows, y));
    check(y.read(dev, vals.data(), 4));
    require_true(vals[0] == 0 && __builtin_isnan(vals[3]));
    check(q::row_max(p, rows, y));
    check(y.read(dev, vals.data(), 4));
    require_true(vals[0] == 1 && vals[1] == high && vals[2] == high && vals[3] == 0);
    check(q::row_mean(p, rows, y));
    check(y.read(dev, vals.data(), 4));
    require_true(vals[0] == 0 && __builtin_fabs(vals[2] / high - 1) < 1e-6 && __builtin_isnan(vals[3]));
    check(q::softmax(p, rows, dst));
    check(y.read(dev, vals.data(), dst.size()));
    for ( usize j = 0; j < width; ++j ) {
      require_true(__builtin_fabs(vals[stride + j] * width - 1) < 1e-6);
      require_true(__builtin_isnan(vals[stride + pitch + j]));
    }
    check(q::layer_norm(p, rows, rows, 0));
    check(x.read(dev, vals.data(), rows.size() + 1));
    const double scale = micron::math::mkbits::sqrt_ns::sqrt(double(width) / (width & ~usize(1)));
    for ( usize j = 0; j < width; ++j ) {
      const double want = j == (width & ~usize(1)) ? 0 : (j & 1) ? scale : -scale;
      require_true(__builtin_fabs(vals[j] - want) < 1e-6 && __builtin_fabs(vals[pitch + j] - want) < 1e-6);
      require_true(!vals[stride + j] && __builtin_isnan(vals[stride + pitch + j]));
    }
    for ( usize start : offsets ) require_true(vals[start + width] == 1234);
  }
  if ( !cpu ) return;
  constexpr usize count = 16385, width = 17;
  gpu::buffer<float> many;
  check(many.allocate(dev, count * width));
  check(dev.fill(many.storage(), 1.f, count * width * sizeof(float)));
  check(q::row_sum(p, batch_view(many, 1, count, width), y));
  check(y.read(dev, vals.data(), count));
  for ( usize i = 0; i < count; ++i ) require_true(vals[i] == width);
}

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("tensor batch layouts and normalized rows");
  sweep<float, 128>(dev);
  sweep<float, 2>(dev);
  long_rows(dev);
  partition_boundaries(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 64>(dev);
  return 1;
}
