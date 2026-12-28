//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/blas/gpu/level3.hpp>

namespace b = micron::math::blas::gpu;
namespace side = micron::math::blas::side;
namespace op = micron::math::blas::op;
namespace uplo = micron::math::blas::uplo;
namespace diag = micron::math::blas::diag;

template<class T, usize W>
void
sweep(cl::device &dev)
{
  sb::test_case("symmetric and triangular operations preserve unstored entries");
  b::plan<T, W> p(dev);
  gpu::buffer<T> a, x, z;
  constexpr usize cap = 265 * 265;
  for ( auto *buf : { &a, &x, &z } ) check(buf->allocate(dev, cap));
  micron::vector<T> u(cap, 0), v(cap, 0), out(cap, 0);
  u32 state = 0x5ca1ed21;
  auto next = [&] { return state = state * 1664525u + 1013904223u; };
  auto sample = [&] { return T(i32(next() % 13) - 6); };
  auto verify = [&](usize rows, usize cols, usize ld, auto ref) {
    check(z.read(dev, out.data(), rows * ld));
    for ( usize i = 0; i < rows; ++i )
      for ( usize j = 0; j < ld; ++j ) {
        const T expected = j < cols ? ref(i, j) : T(-17), actual = out[i * ld + j];
        require_true(__builtin_isnan(expected) ? __builtin_isnan(actual) : actual == expected);
      }
  };
  auto run = [&]<class S, class Op, class U, class D>(usize n, usize k, usize pad) {
    constexpr bool right = micron::same_as<S, side::right>, trans = !micron::same_as<Op, op::none>, upper = micron::same_as<U, uplo::upper>,
                   unit = micron::same_as<D, diag::unit>;
    const usize r = trans ? k : n, c = trans ? n : k, lda = c + pad, ldx = c + pad + 2, ldz = n + pad;
    b::view left(a, r, c, lda), other(x, r, c, ldx), dst(z, n, n, ldz);
    for ( usize i = 0; i < r * ldx; ++i ) {
      u[i] = sample();
      v[i] = sample();
    }
    check(a.write(dev, u.data(), r * lda));
    check(x.write(dev, v.data(), r * ldx));
    auto index = [&](usize i, usize j, usize ld) { return trans ? j * ld + i : i * ld + j; };
    auto stored = [&](usize i, usize j) { return upper ? i <= j : i >= j; };
    for ( bool two : { false, true } ) {
      check(dev.fill(z.storage(), T(-17), cap * sizeof(T)));
      check(two ? b::syr2k<Op, U>(p, left, other, dst, 2, -1) : b::syrk<Op, U>(p, left, dst, 2, -1));
      verify(n, n, ldz, [&](usize i, usize j) {
        if ( !stored(i, j) ) return T(-17);
        T sum{};
        for ( usize t = 0; t < k; ++t ) {
          T ui = u[index(i, t, lda)], uj = u[index(j, t, lda)];
          sum += two ? ui * v[index(j, t, ldx)] + uj * v[index(i, t, ldx)] : ui * uj;
        }
        return T(2 * sum + 17);
      });
    }
    check(b::syrk<Op, U>(p, left, dst, 0, 0));
    verify(n, n, ldz, [&](usize i, usize j) { return T(stored(i, j) ? 0 : -17); });
    const usize m = right ? k : n, h = right ? n : k, ld = h + pad;
    b::view tri(a, n, n, ldz), rhs(x, m, h, ld), result(z, m, h, ld);
    const T nan = __builtin_nan("");
    for ( usize i = 0; i < n; ++i )
      for ( usize j = 0; j < n; ++j ) u[i * ldz + j] = !stored(i, j) ? nan : i == j ? T(2) : sample() / T(512);
    for ( usize i = 0; i < m; ++i )
      for ( usize j = 0; j < ld; ++j ) v[i * ld + j] = j < h ? sample() : T(-17);
    check(a.write(dev, u.data(), n * ldz));
    check(x.write(dev, v.data(), m * ld));
    check(dev.fill(z.storage(), T(-17), cap * sizeof(T)));
    check(b::symm<S, U>(p, tri, rhs, result, 2, -1));
    verify(m, h, ld, [&](usize i, usize j) {
      T sum{};
      for ( usize t = 0; t < n; ++t ) {
        usize row = right ? t : i, col = right ? j : t;
        sum += (stored(row, col) ? u[row * ldz + col] : u[col * ldz + row]) * (right ? v[i * ld + t] : v[t * ld + j]);
      }
      return T(2 * sum + 17);
    });
    if constexpr ( unit ) {
      for ( usize i = 0; i < n; ++i ) u[i * ldz + i] = nan;
      check(a.write(dev, u.data(), n * ldz));
    }
    auto product = [&](usize i, usize j) {
      T sum{};
      for ( usize t = 0; t < n; ++t ) {
        usize row = right ? t : i, col = right ? j : t;
        if ( trans ? stored(col, row) : stored(row, col) )
          sum += (unit && row == col ? T(1) : u[index(row, col, ldz)]) * (right ? v[i * ld + t] : v[t * ld + j]);
      }
      return T(2 * sum);
    };
    check(z.write(dev, v.data(), m * ld));
    check(b::trmm<S, Op, U, D>(p, tri, result, 2));
    verify(m, h, ld, product);
    check(b::trsm<S, Op, U, D>(p, tri, result, T(.5)));
    verify(m, h, ld, [&](usize i, usize j) { return v[i * ld + j]; });
    check(b::trsm(p, b::view(a, m, m), result, 0));
    verify(m, h, ld, [&](usize, usize) { return T{}; });
    if ( n == 7 || n == 31 || n == 65 ) {
      // NOTE: an explicit zero times infinity gives nan but an omitted term has no effect
      const usize t = n / 2, adjacent = upper ^ trans ^ right ? t - 1 : t + 1;
      u[index(right ? t : adjacent, right ? adjacent : t, ldz)] = 0;
      for ( usize j = 0; j < k; ++j ) v[right ? j * ld + t : t * ld + j] = j % 2 ? nan : T(__builtin_inf());
      check(a.write(dev, u.data(), n * ldz));
      check(z.write(dev, v.data(), m * ld));
      check(b::trmm<S, Op, U, D>(p, tri, result, 2));
      verify(m, h, ld, product);
    }
  };
  for ( usize n : { 1u, 7u, 16u, 31u, 32u, 33u, 65u, 131u, 257u } ) {
    const usize k = n > 128 ? 25 : 1 + next() % 37;
    run.template operator()<side::left, op::none, uplo::lower, diag::non_unit>(n, k, 0);
    run.template operator()<side::left, op::trans, uplo::upper, diag::unit>(n, k, 2);
    run.template operator()<side::right, op::none, uplo::upper, diag::non_unit>(n, k, 1);
    run.template operator()<side::right, op::conj_trans, uplo::lower, diag::unit>(n, k, 3);
    run.template operator()<side::left, op::none, uplo::upper, diag::unit>(n, k, 1);
    run.template operator()<side::right, op::trans, uplo::upper, diag::non_unit>(n, k, 0);
    run.template operator()<side::right, op::none, uplo::lower, diag::unit>(n, k, 1);
    run.template operator()<side::left, op::trans, uplo::lower, diag::non_unit>(n, k, 3);
  }
  b::view square(a, 3, 3), rect(x, 3, 5), bad(z, 3, 3, 2), empty(a, 0, 0);
  check(b::syrk(p, empty, empty));
  check(b::trsm(p, empty, empty));
  require_true(b::trmm(p, square, square) == cl::copy_overlap);
  require_true(b::trsm(p, square, square) == cl::copy_overlap);
  require_true(b::symm(p, square, rect, rect) == cl::copy_overlap);
  require_true(b::syrk(p, square, square) == cl::copy_overlap);
  require_true(b::syr2k(p, square, rect, square) == cl::invalid_value);
  require_true(b::syrk(p, rect, bad) == cl::invalid_value);
  require_true(b::trmm(p, rect, square) == cl::invalid_value);
  require_true(b::trsm(p, square, bad) == cl::invalid_value);
  require_true(b::symm(p, square, rect, square) == cl::invalid_value);
  sb::end_test_case();
}

int
main()
{
  cl::device dev;
  open_device(dev);
  sweep<float, 128>(dev);
  sweep<float, 8>(dev);
  if ( dev.info().limits.fp64 ) sweep<double, 32>(dev);
  return 1;
}
