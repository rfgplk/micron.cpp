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
    check(q::layer_norm(p, batch_view(x, 1, 2, n), batch_view(x, 1, 2, n)));
    check(x.read(dev, out.data(), 2 * n));
    for ( usize j = 0; j < n; ++j ) {
      if ( out[n + j] != 0 || !(__builtin_fabs(out[j] - ((j & 1) ? 1 : -1)) < 1e-6) )
        sb::print("large values width ", n, " result ", out[j], " constant ", out[n + j]);
      require_true(__builtin_fabs(out[j] - ((j & 1) ? 1 : -1)) < 1e-6);
      require_true(out[n + j] == 0);
    }
  }
  constexpr usize flat = cap - 1;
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

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("tensor batch layouts and normalized rows");
  sweep<float, 128>(dev);
  sweep<float, 2>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 64>(dev);
  return 1;
}
