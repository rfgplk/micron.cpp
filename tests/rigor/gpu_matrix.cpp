//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/matrix/dynmat.hpp>
#include <micron/math/matrix/gpu/host.hpp>

namespace mx = micron::math::matrix::gpu;
using micron::math::dynmat;
using micron::math::mat;

template<class T, usize W>
void
sweep(cl::device &dev)
{
  sb::test_case("dense rows and transposed tiles match scalar indexing");
  mx::plan<T, W> p(dev);
  mx::buffer<T> a, b, c;
  constexpr usize cap = 157 * 157;
  check(a.allocate(dev, cap));
  check(b.allocate(dev, cap));
  check(c.allocate(dev, cap));
  micron::vector<T> x(cap, 0), y(cap, 0), z(cap, 0);
  u32 state = 0xc1ab9237;
  auto next = [&] { return state = 1664525u * state + 1013904223u; };
  for ( usize i = 0; i < cap; ++i ) {
    x[i] = T(i32(next() % 199) - 99);
    y[i] = T(i32(next() % 199) - 99);
  }
  check(a.write(dev, x.data(), cap));
  check(b.write(dev, y.data(), cap));
  constexpr usize edges[]{ 1, 2, 3, 4, 5, 15, 16, 17, 31, 32, 33, 63, 64, 65, 127, 128, 129 };
  for ( usize t = 0; t < 27; ++t ) {
    const usize m = t < 17 ? edges[t] : 1 + next() % 142, n = t < 17 ? edges[16 - t] : 1 + next() % 142;
    const usize u = n + (t % 2 ? 0 : 3), v = n + (t % 2 ? 0 : 5), w = n + (t % 2 ? 0 : 7);
    mx::view left(a, m, n, u), right(b, m, n, v), out(c, m, n, w);
    require_true(left.size() == (m - 1) * u + n);
    auto clear = [&] { check(dev.fill(c.storage(), T(-7001), cap * sizeof(T))); };
    auto verify = [&](usize r, usize d, usize ld, auto fn) {
      check(c.read(dev, z.data(), r * ld + 1));
      for ( usize i = 0; i < r; ++i )
        for ( usize j = 0; j < ld; ++j ) require_true(z[i * ld + j] == (j < d ? fn(i, j) : T(-7001)));
      require_true(z[r * ld] == T(-7001));
    };
    clear();
    check(mx::transpose(p, left, mx::view(c, n, m, m + 1)));
    verify(n, m, m + 1, [&](usize i, usize j) { return x[j * u + i]; });
    clear();
    check(mx::add(p, left, right, out));
    verify(m, n, w, [&](usize i, usize j) { return x[i * u + j] + y[i * v + j]; });
    check(mx::subtract(p, out, right, out));
    verify(m, n, w, [&](usize i, usize j) { return x[i * u + j]; });
    check(mx::hadamard(p, left, right, out));
    verify(m, n, w, [&](usize i, usize j) { return x[i * u + j] * y[i * v + j]; });
  }
  const auto before = dev.stats();
  mx::view square(a, 3, 3), empty(a, 0, 9);
  require_true(mx::transpose(p, square, square) == cl::copy_overlap);
  require_true(mx::transpose(p, square, empty) == cl::invalid_value);
  require_true(mx::add(p, square, square, mx::view(a, 3, 3, 4)) == cl::invalid_value);
  require_true(mx::subtract(p, square, mx::view(b, 3, 3, 2), square) == cl::invalid_value);
  require_true(mx::view(c, cap, 2).check(p) == cl::invalid_value);
  require_true(!mx::view(c, 3, 2, mx::max_count).valid());
  require_true(!mx::view(c, ~usize{}, 0).valid());
  require_true(!mx::view(c, 1, ~usize{}).valid());
  check(mx::transpose(p, empty, mx::view(c, 9, 0)));
  check(mx::hadamard(p, empty, empty, empty));
  require_true(dev.stats().dispatches == before.dispatches);
  sb::end_test_case();
}

void
host_matrices(cl::device &dev)
{
  using micron::math::matrix::row_view;
  mx::workspace<float> ws(dev);
  auto transfers = [&](const cl::compute_stats &before, usize up, usize down) {
    require_true(dev.stats().uploaded_bytes - before.uploaded_bytes == up * sizeof(float));
    require_true(dev.stats().downloaded_bytes - before.downloaded_bytes == down * sizeof(float));
  };

  sb::test_case("host matrices reuse staging and preserve row gaps");
  const mat<float, 2, 3> a{ 1, 2, 3, 4, 5, 6 };
  dynmat<float> b(2, 3, 2.0f);
  float storage[16];
  for ( auto &v : storage ) v = -31;
  row_view<float> out(storage + 1, 2, 3, 7);
  const auto cold = dev.stats();
  check(mx::add(ws, a, b, out));
  transfers(cold, 6 + 6 + 10, 10);
  require_true(dev.stats().allocations == cold.allocations + 3);
  for ( usize i = 0; i < 2; ++i )
    for ( usize j = 0; j < 7; ++j ) require_true(storage[1 + i * 7 + j] == (j < 3 ? a.at(i, j) + 2 : -31));
  require_true(storage[0] == -31 && storage[15] == -31);
  const auto warm = dev.stats();
  check(mx::add(ws, a, b, out));
  transfers(warm, 22, 10);
  require_true(dev.stats().allocations == warm.allocations);
  check(mx::subtract(ws, out, a, out));
  check(mx::hadamard(ws, a, out, b));
  for ( usize i = 0; i < 6; ++i ) require_true(b[i] == 2 * a[i]);

  auto transposed = dynmat<float>::with_ld(3, 2, 4);
  for ( usize i = 0; i < transposed.size(); ++i ) transposed[i] = -55;
  const auto before_transpose = dev.stats();
  check(mx::transpose(ws, a, transposed));
  transfers(before_transpose, 6 + 10, 10);
  for ( usize i = 0; i < 3; ++i )
    for ( usize j = 0; j < 4; ++j ) require_true(transposed[i * 4 + j] == (j < 2 ? a.at(j, i) : -55));
  mat<float, 2, 2> square{ 1, 2, 3, 4 };
  check(mx::transpose(ws, square, square));
  require_true(square[0] == 1 && square[1] == 3 && square[2] == 2 && square[3] == 4);
  sb::end_test_case();

  sb::test_case("host matrix products transpose inputs and skip unused transfers");
  const float data[]{ 1, 2, 3, 4, -80, 5, 6, 7, 8, -80, 9, 10, 11, 12 };
  const row_view<const float> rhs(data, 3, 4, 5);
  mat<float, 4, 3> rt{};
  check(mx::transpose(ws, rhs, rt));
  mat<float, 2, 4> packed{};
  auto verify = [&](const auto &result, float scale, float offset) {
    for ( usize i = 0; i < 2; ++i )
      for ( usize j = 0; j < 4; ++j ) {
        float sum{};
        for ( usize t = 0; t < 3; ++t ) sum += a.at(i, t) * rhs.at(t, j);
        require_true(result.at(i, j) == scale * sum + offset);
      }
  };
  const auto overwrite = dev.stats();
  check(mx::matmul(ws, a, rhs, packed));
  transfers(overwrite, 6 + 14, 8);
  verify(packed, 1, 0);
  check(mx::matmul<true, false>(ws, transposed, rhs, packed, 2, -1));
  verify(packed, 1, 0);
  check(mx::matmul<false, true>(ws, a, rt, packed, -2));
  verify(packed, -2, 0);
  auto padded = dynmat<float>::with_ld(2, 4, 7);
  for ( usize i = 0; i < padded.size(); ++i ) padded[i] = 9;
  const auto accumulate = dev.stats();
  check(mx::matmul<true, true>(ws, transposed, rt, padded, 3, -2));
  transfers(accumulate, 10 + 12 + 11, 11);
  verify(padded, 3, -18);
  for ( usize i = 0; i < 2; ++i )
    for ( usize j = 4; j < 7; ++j ) require_true(padded[i * 7 + j] == 9);

  const auto scale = dev.stats();
  check(mx::matmul(ws, a, rhs, packed, 0, -0.5f));
  transfers(scale, 8, 8);
  verify(packed, 1, 0);
  const row_view<const float> left_empty(nullptr, 2, 0), right_empty(nullptr, 0, 4);
  const auto zero = dev.stats();
  check(mx::matmul(ws, left_empty, right_empty, packed));
  transfers(zero, 0, 8);
  verify(packed, 0, 0);
  check(mx::matmul(ws, left_empty, right_empty, padded, 1, 2));
  verify(padded, 6, -36);

  const auto shared = dev.stats();
  check(mx::matmul(ws, square, square, square, 1, 1));
  transfers(shared, 8, 4);
  require_true(square[0] == 8 && square[1] == 18 && square[2] == 12 && square[3] == 26);
  sb::end_test_case();

  sb::test_case("host matrix rejection and empty outputs do not access the queue");
  const auto before = dev.stats();
  row_view<float> missing(nullptr, 2, 3), invalid(storage, 2, 3, 2), empty(nullptr, 0, 3), empty_t(nullptr, 3, 0);
  dynmat<float> short_storage(2, 3);
  short_storage.ld = 4;
  require_true(mx::add(ws, a, b, missing) == cl::invalid_value);
  require_true(mx::add(ws, invalid, b, out) == cl::invalid_value);
  require_true(mx::subtract(ws, a, short_storage, out) == cl::invalid_value);
  require_true(mx::hadamard(ws, a, b, packed) == cl::invalid_value);
  require_true(mx::transpose(ws, a, out) == cl::invalid_value);
  require_true(mx::transpose(ws, missing, transposed) == cl::invalid_value);
  require_true(mx::matmul(ws, a, b, packed) == cl::invalid_value);
  require_true(mx::matmul<true>(ws, a, rhs, packed) == cl::invalid_value);
  require_true(mx::matmul(ws, invalid, rhs, packed) == cl::invalid_value);
  check(mx::transpose(ws, empty, empty_t));
  check(mx::add(ws, empty, empty, empty));
  transfers(before, 0, 0);
  require_true(dev.stats().allocations == before.allocations && dev.stats().dispatches == before.dispatches);
  sb::end_test_case();
}

int
main()
{
  cl::device dev;
  open_device(dev);
  sweep<float, 128>(dev);
  sweep<f32, 32>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 256>(dev);
  host_matrices(dev);
  return 1;
}
