//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/blas/gpu/mixed.hpp>
namespace bm = micron::math::blas::mixed;
namespace bg = micron::math::blas::gpu;
namespace cg = micron::math::compute::gpu;
using micron::math::bfloat16;
using micron::math::float16;

template<bool ta, bool tb, class A, class B, class T, usize W>
void
product(gpu::plan<T, W> &p)
{
  auto &dev = p.device();
  constexpr usize m = 67, n = 69, k = 37, lda = (ta ? m : k) + 1, ldb = (tb ? k : n) + 2, ldc = n + 3;
  constexpr usize na = (ta ? k : m) * lda, nb = (tb ? n : k) * ldb, nc = m * ldc;
  micron::vector<A> a(na);
  micron::vector<B> b(nb);
  micron::vector<T> c(nc, T(-5)), ref(nc, T(-5));
  u32 seed = 0x9efe36b7;
  auto sample = [&]() {
    seed = 1664525u * seed + 1013904223u;
    return float(i32(seed % 255) - 127);
  };
  for ( usize i = 0; i < na; ++i ) a[i] = A(sample());
  for ( usize i = 0; i < nb; ++i ) b[i] = B(sample());
  cg::buffer<A> x;
  cg::buffer<B> y;
  cg::buffer<T> z;
  check(x.allocate(dev, na));
  check(y.allocate(dev, nb));
  check(z.allocate(dev, nc));
  check(x.write(dev, a.data(), na));
  check(y.write(dev, b.data(), nb));
  check(z.write(dev, c.data(), nc));
  auto u = cg::batch_view(x, 1, ta ? k : m, ta ? m : k, lda);
  auto v = cg::batch_view(y, 1, tb ? n : k, tb ? k : n, ldb);
  auto out = cg::batch_view(z, 1, m, n, ldc);
  if constexpr ( bm::integer_accumulator<T> ) {
    require_true(bm::gemm_i8_row(ta, tb, m, n, k, a.data(), lda, -123, b.data(), ldb, 111, ref.data(), ldc) == bm::status::ok);
    check(bg::gemm_i8_row<ta, tb>(p, u, v, out, -123, 111));
    require_true(bg::gemm_i8_row<ta, tb>(p, u, v, out, -129) == cl::invalid_value);
    require_true(bg::gemm_i8_row<ta, tb>(p, u, v, out, 0, 128) == cl::invalid_value);
  } else {
    require_true(bm::gemm_row(ta, tb, m, n, k, T(0.5), a.data(), lda, b.data(), ldb, T(-2), ref.data(), ldc) == bm::status::ok);
    check(bg::gemm_row<ta, tb>(p, u, v, out, 0.5, -2));
    require_true(bg::gemm_row<ta, tb>(p, u, v, cg::batch_view(z, 1, m, n, n - 1)) == cl::invalid_value);
  }
  check(z.read(dev, c.data(), nc));
  for ( usize i = 0; i < nc; ++i ) require_true(c[i] == ref[i]);
  if constexpr ( bm::integer_accumulator<T> )
    check(bg::gemm_i8_row(p, cg::batch_view(x, 1, m, 0), cg::batch_view(y, 1, 0, n), out));
  else
    check(bg::gemm_row<ta, tb>(p, u, v, out, 0, 0));
  check(z.read(dev, c.data(), nc));
  for ( usize i = 0; i < nc; ++i ) require_true(c[i] == (i % ldc < n ? 0 : -5));
}

void
accumulator_limit(gpu::plan<i32> &p)
{
  auto &dev = p.device();
  constexpr usize k = bm::max_i8_terms<i32>;
  cg::buffer<i8> x;
  cg::buffer<i32> out;
  check(x.allocate(dev, k + 1));
  check(out.allocate(dev, 1));
  check(dev.fill(x.storage(), i8(127), k + 1));
  auto product = [&](usize terms) {
    return bg::gemm_i8_row(p, cg::batch_view(x, 1, 1, terms), cg::batch_view(x, 1, terms, 1), cg::batch_view(out, 1, 1, 1), -128, -128);
  };
  check(product(k));
  require_true(product(k + 1) == cl::invalid_value);
  i32 value{};
  check(out.read(dev, &value, 1));
  require_true(value == i32(k * 65025));
}

template<class H>
void
decode(gpu::plan<float> &p)
{
  auto &dev = p.device();
  constexpr bool half = micron::is_same_v<H, float16>;
  constexpr H values[] = { H(1.f),  H(-0.3f),   H::from_bits(half ? 1 : 0x0080),     H::from_bits(half ? 0x7bff : 0x7f7f),
                           H(0.1f), H(-0.125f), H::from_bits(half ? 0x83ff : 0x8081) };
  constexpr usize n = sizeof(values) / sizeof(H);
  cg::buffer<H> x;
  cg::buffer<float> z;
  check(x.allocate(dev, n));
  check(x.write(dev, values, n));
  check(z.allocate(dev, n));
  auto one = cg::batch_view(x, 1, 1, 1), row = cg::batch_view(x, 1, 1, n);
  float result[n]{};
  for ( u32 transpose = 0; transpose < 2; ++transpose ) {
    if ( transpose )
      check(bg::gemm_row<true>(p, row, one, cg::batch_view(z, 1, n, 1)));
    else
      check(bg::gemm_row(p, one, row, cg::batch_view(z, 1, 1, n)));
    check(z.read(dev, result, n));
    for ( usize i = 0; i < n; ++i ) require_true(result[i] == values[i].to_float());
  }
}

template<class T>
void
rounding(cl::device &dev)
{
  gpu::plan<T> p(dev);
  cg::buffer<T> x;
  cg::buffer<i8> y;
  constexpr usize n = 1027;
  micron::vector<T> host(n);
  micron::vector<i8> out(n);
  for ( usize i = 0; i < n; ++i ) host[i] = T(i32(i) - 512) / 8;
  host[0] = __builtin_inf();
  host[1] = -__builtin_inf();
  host[2] = __builtin_nan("");
  check(x.allocate(dev, n));
  check(y.allocate(dev, n));
  check(x.write(dev, host.data(), n));
  for ( usize len = 0; len < 9; ++len ) {
    check(dev.fill(y.storage(), i8(17), 9));
    check(bg::quantize_i8(p, x, y, len, 0.25, 9));
    check(y.read(dev, out.data(), 9));
    for ( usize i = 0; i < 9; ++i ) require_true(out[i] == (i < len ? bm::quantize_i8(host[i], T(0.25), 9) : 17));
  }
  check(bg::quantize_i8(p, x, y, n, 0.25, 9));
  check(y.read(dev, out.data(), n));
  for ( usize i = 0; i < n; ++i ) require_true(out[i] == bm::quantize_i8(host[i], T(0.25), 9));
  require_true(bg::quantize_i8(p, x, y, n, 0) == cl::invalid_value);
  require_true(bg::quantize_i8(p, x, y, n, 1, 128) == cl::invalid_value);
  using traits = micron::math::ieee::traits<T>;
  using U = typename traits::uint_type;
  constexpr U unit = traits::implicit_one;
  // NOTE: a reciprocal multiply may land on the wrong side of an exact half.
  // Check both neighbors as well as the tie, including the final scalar lanes.
  constexpr T divisors[] = { T(3), T(13), T(0.1), T(0.3), T(0x1.6p-120), T(0x1.6p110) };
  for ( T scale : divisors ) {
    for ( i32 zero : { -128, 0, 127 } ) {
      for ( usize i = 0; i < n; ++i ) {
        const T tie = (T(i32((i / 3) % 255) - 128 - zero) + T(0.5)) * scale;
        const U raw = __builtin_bit_cast(U, tie);
        host[i] = __builtin_bit_cast(T, U(raw + i % 3 - 1));
      }
      check(x.write(dev, host.data(), n));
      check(bg::quantize_i8(p, x, y, n, scale, zero));
      check(y.read(dev, out.data(), n));
      for ( usize i = 0; i < n; ++i ) require_true(out[i] == bm::quantize_i8(host[i], scale, zero));
    }
  }
  constexpr U scales[] = { 1, 2, 3, unit / 2, unit - 1, unit, unit + 1, 2 * unit - 1, 2 * unit };
  constexpr U edges[] = { 0, 1, unit - 1, unit, unit + 3, 2 * unit - 1, 2 * unit, 3 * unit, 9 * unit, 10 * unit, traits::exp_mask - 1 };
  host[0] = __builtin_inf();
  host[1] = -__builtin_inf();
  host[2] = __builtin_nan("");
  usize pos = 3;
  for ( U bits : edges ) {
    host[pos++] = __builtin_bit_cast(T, bits);
    host[pos++] = __builtin_bit_cast(T, U(bits | traits::sign_mask));
  }
  for ( usize i = pos; i < n; ++i ) host[i] = __builtin_bit_cast(T, U((i & 1 ? traits::sign_mask : 0) | (i / 2)));
  check(x.write(dev, host.data(), n));
  for ( U bits : scales ) {
    const T scale = __builtin_bit_cast(T, bits);
    check(bg::quantize_i8(p, x, y, n, scale, 9));
    check(y.read(dev, out.data(), n));
    for ( usize i = 0; i < n; ++i ) require_true(out[i] == bm::quantize_i8(host[i], scale, 9));
  }
  require_true(bg::quantize_i8(p, x, y, n, __builtin_bit_cast(T, U(traits::sign_mask | 1))) == cl::invalid_value);
  require_true(bg::quantize_i8(p, x, y, n, __builtin_inf()) == cl::invalid_value);
  require_true(bg::quantize_i8(p, x, y, n, __builtin_nan("")) == cl::invalid_value);
}

void
widen(gpu::plan<double, 64> &p)
{
  auto &dev = p.device();
  constexpr bfloat16 values[]{ bfloat16::from_bits(1), bfloat16::from_bits(0x8002), bfloat16::from_bits(127), bfloat16::from_bits(0x8080),
                               bfloat16::from_bits(3) };
  constexpr double scale = 0x1p133, expected[]{ 1, -2, 127, -128, 3 };
  cg::buffer<bfloat16> x;
  cg::buffer<double> y, z;
  check(x.allocate(dev, 65537));
  check(y.allocate(dev, 65537));
  check(z.allocate(dev, 5));
  check(x.write(dev, values, 5));
  check(y.write(dev, &scale, 1));
  check(bg::gemm_row(p, cg::batch_view(y, 1, 1, 1), cg::batch_view(x, 1, 1, 5), cg::batch_view(z, 1, 1, 5)));
  double out[5]{};
  check(z.read(dev, out, 5));
  for ( usize i = 0; i < 5; ++i ) require_true(out[i] == expected[i]);
  check(dev.fill(x.storage(), u16(1), 65537 * sizeof(bfloat16)));
  check(dev.fill(y.storage(), scale, 65537 * sizeof(double)));
  check(bg::gemm_row(p, cg::batch_view(y, 1, 1, 65537), cg::batch_view(x, 1, 65537, 1), cg::batch_view(z, 1, 1, 1)));
  check(z.read(dev, out, 1));
  require_true(out[0] == 65537);
}

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("mixed operands with padded tails and signed zero points");
  gpu::plan<float> p(dev);
  gpu::plan<i32> ip(dev);
  gpu::plan<i64, 8> lp(dev);
  product<false, false, float16, bfloat16>(p);
  product<true, false, float16, float16>(p);
  product<false, true, bfloat16, float>(p);
  product<true, true, bfloat16, bfloat16>(p);
  product<false, false, i8, i8>(ip);
  product<true, true, i8, i8>(lp);
  accumulator_limit(ip);
  decode<float16>(p);
  decode<bfloat16>(p);
  rounding<float>(dev);
  if ( dev.info().limits.fp64 ) {
    gpu::plan<double, 64> dp(dev);
    product<true, false, float16, double>(dp);
    product<true, false, bfloat16, double>(dp);
    widen(dp);
    rounding<double>(dev);
  }
  return 1;
}
