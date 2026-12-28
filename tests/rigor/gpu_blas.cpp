//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/blas/gpu/blas.hpp>

namespace
{
namespace b = micron::math::blas::gpu;
static_assert(b::real<float> && b::real<double> && !b::real<i64>);

u32 seed = 0x4acd989a;

i32
sample()
{
  seed ^= seed << 13;
  seed ^= seed >> 17;
  seed ^= seed << 5;
  return static_cast<i32>(seed % 7) - 3;
}

template<class T, usize W>
void
vectors(gpu::plan<T, W> &p)
{
  auto &dev = p.device();
  constexpr usize cap = W * 2048 + 23;
  micron::vector<T> u(cap), v(cap), out(cap);
  gpu::buffer<T> x, y;
  T result = 11;
  auto before = dev.stats();
  check(b::dot(p, x, y, 0, result));
  require_true(result == 0);
  check(b::asum(p, x, 0, result));
  check(b::nrm2(p, x, 0, result));
  check(b::axpy(p, x, y, 0, 1));
  check(b::axpby(p, x, y, 0, 1, 1));
  check(b::scal(p, y, 0, 1));
  require_true(result == 0 && dev.stats().dispatches == before.dispatches);
  check(x.allocate(dev, cap));
  check(y.allocate(dev, cap));
  require_true(b::nrm2(p, x, cap + 1, result) == cl::invalid_value);
  require_true(b::asum(p, x, cap + 1, result) == cl::invalid_value);
  require_true(b::dot(p, x, y, cap + 1, result) == cl::invalid_value);
  require_true(b::scal(p, x, cap + 1, 1) == cl::invalid_value);
  require_true(b::axpy(p, x, y, cap + 1, 1) == cl::invalid_value);
  require_true(b::axpby(p, x, y, cap + 1, 1, 1) == cl::invalid_value);
  for ( usize i = 0; i < cap; ++i ) {
    u[i] = static_cast<T>(sample());
    v[i] = static_cast<T>(sample());
  }
  check(x.write(dev, u.data(), cap));
  const usize sizes[] = { 1, 2, W - 1, W, W + 1, 4 * W - 1, 4 * W, 4 * W + 1, cap - 1 };
  for ( usize n : sizes ) {
    check(y.write(dev, v.data(), n + 1));
    T dot{}, asum{};
    double squares{};
    for ( usize j = 0; j < n; ++j ) {
      dot += u[j] * v[j];
      asum += u[j] < 0 ? -u[j] : u[j];
      squares += u[j] * u[j];
    }
    before = dev.stats();
    check(b::dot(p, x, y, n, result));
    require_true(dot == result);
    check(b::asum(p, x, n, result));
    require_true(asum == result);
    check(b::nrm2(p, x, n, result));
    const double ratio = squares ? static_cast<double>(result) * result / squares : 1;
    require_true(ratio > 0.99999 && ratio < 1.00001 && (squares || result == 0));
    require_true(dev.stats().downloaded_bytes - before.downloaded_bytes == sizeof(T) * 3);
    check(b::scal(p, y, n, 2));
    check(b::axpy(p, x, y, n, 3));
    check(b::axpby(p, x, y, n, -1, 2));
    require_true(dev.stats().uploaded_bytes == before.uploaded_bytes);
    check(y.read(dev, out.data(), n + 1));
    for ( usize i = 0; i < n; ++i ) require_true(out[i] == 5 * u[i] + 4 * v[i]);
    require_true(out[n] == v[n]);
  }

  const T scale = sizeof(T) == 4 ? static_cast<T>(1e24) : static_cast<T>(1e210);
  for ( usize len = 2; len <= 4; len += 2 ) {
    T pair[] = { 3 * scale, -4 * scale, 0, 0 };
    check(x.write(dev, pair, len));
    check(b::nrm2(p, x, len, result));
    require_true(result / scale > 4.99999 && result / scale < 5.00001);
    pair[0] = 3 / scale;
    pair[1] = -4 / scale;
    check(x.write(dev, pair, len));
    check(b::nrm2(p, x, len, result));
    require_true(result * scale > 4.99999 && result * scale < 5.00001);
    pair[0] = pair[1] = 0;
    check(x.write(dev, pair, len));
    check(b::nrm2(p, x, len, result));
    require_true(result == 0);
    pair[0] = pair[1] = static_cast<T>(__builtin_inf());
    check(x.write(dev, pair, len));
    check(b::nrm2(p, x, len, result));
    require_true(__builtin_isinf(result));
    pair[1] = static_cast<T>(__builtin_nan(""));
    check(x.write(dev, pair, len));
    check(b::nrm2(p, x, len, result));
    require_true(__builtin_isnan(result));
  }
}

template<class T, usize W>
void
matrix(gpu::plan<T, W> &p, usize rows, usize cols, usize pad)
{
  auto &dev = p.device();
  const usize ld = cols + pad, side = rows > cols ? rows : cols, count = rows * ld;
  micron::vector<T> u(side), v(side + 1), out(side + 1), a(count), after(count);
  gpu::buffer<T> x, y, m;
  check(x.allocate(dev, side));
  check(y.allocate(dev, side + 1));
  check(m.allocate(dev, count));
  for ( usize i = 0; i < side; ++i ) {
    u[i] = static_cast<T>(sample());
    v[i] = static_cast<T>(sample());
  }
  v[side] = 11;
  for ( usize i = 0; i < count; ++i ) a[i] = static_cast<T>(sample());
  check(x.write(dev, u.data(), side));
  check(m.write(dev, a.data(), count));
  const b::view mat(m, rows, cols, ld);
  auto test = [&]<bool Transpose>(T alpha, T beta) {
    const usize inner = Transpose ? rows : cols, outer = Transpose ? cols : rows;
    if ( beta == 0 )
      check(gpu::fill(p, y, side + 1, static_cast<T>(__builtin_nan(""))));
    else
      check(y.write(dev, v.data(), side + 1));
    const auto before = dev.stats();
    check(b::gemv<Transpose>(p, mat, x, y, alpha, beta));
    const auto &s = dev.stats();
    require_true(s.dispatches == before.dispatches + 1 && s.blocking_calls == before.blocking_calls);
    check(y.read(dev, out.data(), side + 1));
    for ( usize i = 0; i < outer; ++i ) {
      T sum{};
      for ( usize j = 0; j < inner; ++j ) sum += u[j] * a[Transpose ? j * ld + i : i * ld + j];
      require_true(out[i] == alpha * sum + beta * v[i]);
    }
    for ( usize i = outer; i <= side; ++i ) require_true(beta == 0 ? __builtin_isnan(out[i]) : out[i] == v[i]);
  };
  test.template operator()<false>(1, 0);
  test.template operator()<false>(-3, 2);
  test.template operator()<true>(1, 0);
  test.template operator()<true>(-2, 3);
  check(y.write(dev, v.data(), side + 1));
  check(b::ger(p, mat, x, y, -2));
  check(m.read(dev, after.data(), count));
  for ( usize i = 0; i < rows; ++i )
    for ( usize j = 0; j < ld; ++j ) require_true(after[i * ld + j] == a[i * ld + j] - (j < cols ? 2 * u[i] * v[j] : 0));
}

template<class T, usize W>
void
sweep(cl::device &dev)
{
  gpu::plan<T, W> p(dev);
  vectors(p);
  const usize cases[][2]
      = { { 1, 1 }, { 1, 31 }, { 3, 2049 }, { W, W - 1 }, { W + 1, W }, { 131, 257 }, { 257, 31 }, { 129, 2049 }, { W + 1, 2 * W + 1 } };
  for ( auto &shape : cases ) matrix(p, shape[0], shape[1], static_cast<usize>(sample() + 3));
}

void
invalid(cl::device &dev)
{
  gpu::plan<float> p(dev);
  gpu::buffer<float> x, y, a, empty;
  check(x.allocate(dev, 4));
  check(y.allocate(dev, 4));
  check(a.allocate(dev, 16));
  gpu::buffer<float> input, output;
  check(input.allocate(dev, 4, cl::buffer_access::read_only));
  check(output.allocate(dev, 4, cl::buffer_access::write_only));
  check(dev.fill(input.storage(), 2.f, 4 * sizeof(float)));
  check(dev.fill(output.storage(), __builtin_nanf(""), 4 * sizeof(float)));
  check(b::axpby(p, input, output, 4, 3, 0));
  float value{};
  check(output.read(dev, &value, 1));
  require_true(value == 6);
  check(dev.fill(x.storage(), __builtin_nanf(""), 4 * sizeof(float)));
  check(dev.fill(y.storage(), 3.f, 4 * sizeof(float)));
  check(b::axpy(p, x, y, 4, 0));
  check(b::axpby(p, x, y, 4, 0, 2));
  check(y.read(dev, &value, 1));
  require_true(value == 6);
  check(b::axpby(p, output, output, 4, 0, 0));
  check(output.read(dev, &value, 1));
  require_true(!value);
  const auto before = dev.stats();
  require_true(b::axpby(p, input, output, 4, 1, 1) == cl::invalid_operation);
  require_true(b::axpby(p, output, y, 4, 1, 0) == cl::invalid_operation);
  require_true(b::axpby(p, x, input, 4, 0, 0) == cl::invalid_operation);
  require_true(b::nrm2(p, output, 4, value) == cl::invalid_operation);
  require_true(b::gemv(p, b::view(a, 4, 4), input, output, 1, 1) == cl::invalid_operation);
  const b::view m(a, 4, 4);
  require_true(b::gemv(p, b::view(a, 4, 4, 3), x, y) == cl::invalid_value);
  require_true(b::gemv(p, b::view(a, 4, 4, 5), x, y) == cl::invalid_value);
  require_true(b::gemv(p, m, x, empty) == cl::invalid_value);
  require_true(b::gemv<true>(p, m, empty, y) == cl::invalid_value);
  require_true(b::gemv(p, m, x, x) == cl::copy_overlap);
  require_true(b::gemv(p, m, x, a) == cl::copy_overlap);
  require_true(b::ger(p, m, a, x) == cl::copy_overlap);
  require_true(b::ger(p, m, x, a) == cl::copy_overlap);
  require_true(b::ger(p, m, x, empty) == cl::invalid_value);
  require_true(b::ger(p, m, empty, y) == cl::invalid_value);
  require_true(b::ger(p, b::view(a, 4, 4, 5), x, y) == cl::invalid_value);
  check(b::gemv(p, m, x, y, 0, 1));
  check(b::ger(p, m, x, y, 0));
  check(b::ger(p, b::view(empty, 0, 4), empty, empty));
  check(b::gemv(p, b::view(empty, 0, 4), empty, empty));
  require_true(dev.stats().dispatches == before.dispatches);
  float row[4] = { 1, 2, 3, 4 };
  check(y.write(dev, row, 4));
  check(b::axpby(p, y, y, 4, 0.5f, 0.5f));
  check(b::axpy(p, y, y, 4, 1));
  check(y.read(dev, row, 4));
  for ( usize i = 0; i < 4; ++i ) require_true(row[i] == 2 * (i + 1));
  check(b::scal(p, y, 4, 0.5f));
  check(b::gemv<true>(p, b::view(empty, 0, 4), empty, y, 2, 3));
  check(y.read(dev, row, 4));
  for ( usize i = 0; i < 4; ++i ) require_true(row[i] == 3 * (i + 1));
  check(b::gemv(p, m, x, y, 0, 0));
  check(y.read(dev, row, 4));
  for ( auto v : row ) require_true(v == 0);
}
}      // namespace

int
main()
{
  cl::device dev;
  open_device(dev);
  sb::test_case("vector reductions and padded matrix operations against scalar loops");
  sweep<float, 128>(dev);
  sweep<float, 2>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 64>(dev);
  sb::test_case("alias rejection invalid dimensions and zero contraction");
  invalid(dev);
  return 1;
}
