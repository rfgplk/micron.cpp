//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/linalg.hpp"
#include "../../src/math/linalg/spd.hpp"
#include "../../src/math/rng/engines.hpp"
#include "../snowball/snowball.hpp"

namespace
{
using namespace micron::math::linalg;
namespace dc = micron::math::linalg::decomp;
using sb::require_true;

template<class F, usize M, usize K, usize N>
void
products(micron::math::rng::splitmix64 &g)
{
  mat<F, M, K> a{};
  mat<F, K, N> b{};
  vec<F, K> x{};
  auto draw = [&] { return F(i32(g.next() >> 48) - 32768) / F(16384); };
  for ( usize i = 0; i < M * K; ++i ) a.data[i] = draw();
  for ( usize i = 0; i < K * N; ++i ) b.data[i] = draw();
  for ( usize i = 0; i < K; ++i ) x.data[i] = draw();
  auto c = ops::gemm(a, b);
  auto y = ops::gemv(a, x);
  const f64 eps = sizeof(F) == 4 ? 1e-5 : 1e-12;
  for ( usize i = 0; i < M; ++i ) {
    for ( usize j = 0; j <= N; ++j ) {
      f64 sum = 0;
      for ( usize k = 0; k < K; ++k ) sum += f64(a.at(i, k)) * f64(j == N ? x.data[k] : b.at(k, j));
      require_true(micron::math::fabs(f64(j == N ? y.data[i] : c.at(i, j)) - sum) < eps);
    }
  }
}

template<class F>
void
inverse(micron::math::rng::splitmix64 &g)
{
  for ( usize n = 1; n <= 35; ++n ) {
    auto a = dynmat<F>::with_ld(n, n, n + 3);
    auto s = dynmat<F>::with_ld(n, n, n + 1);
    for ( usize i = 0; i < n; ++i ) {
      for ( usize j = 0; j <= i; ++j ) {
        const F v = i == j ? F(n + 1) : F(i32(g.next() >> 48) - 32768) / F(32768);
        s.at(i, j) = s.at(j, i) = v;
      }
    }
    for ( usize i = 0; i < n; ++i ) {
      for ( usize j = 0; j < n; ++j ) a.at(i, j) = s.at(n - i - 1, j);
      s.data()[i * s.ld + n] = micron::math::ieee::qnan_v<F>();
      a.data()[i * a.ld + n] = micron::math::ieee::qnan_v<F>();
    }
    const auto x = dc::inv(a);
    for ( usize i = 0; i < n; ++i )
      for ( usize j = i + 1; j < n; ++j ) s.at(i, j) = micron::math::ieee::qnan_v<F>();
    const auto y = spd::inv_sympd(s);
    require_true(!x.singular && y.spd);
    const f64 eps = sizeof(F) == 4 ? 1e-5 : 1e-12;
    for ( usize i = 0; i < n; ++i )
      for ( usize j = 0; j < n; ++j ) {
        f64 first = 0, second = 0;
        for ( usize k = 0; k < n; ++k ) {
          first += f64(a.at(i, k)) * x.X.at(k, j);
          second += f64(a.at(n - 1 - i, k)) * y.X.at(k, j);
        }
        require_true(micron::math::fabs(first - f64(i == j)) < eps);
        require_true(micron::math::fabs(second - f64(i == j)) < eps);
      }
  }
}
}      // namespace

int
main()
{
  micron::math::rng::splitmix64 g{ 0x2d819308dc105f49ULL };
  sb::test_case("dense matrix and vector products match scalar sums across tile tails");
  for ( int i = 0; i < 32; ++i ) {
    products<f32, 16, 16, 16>(g);
    products<f32, 8, 7, 9>(g);
    products<f64, 10, 9, 10>(g);
    products<f64, 8, 8, 8>(g);
    products<f64, 5, 4, 7>(g);
  }
  sb::end_test_case();
  sb::test_case("permuted and symmetric inverses reconstruct identity with padded input");
  inverse<f64>(g);
  inverse<f32>(g);
  sb::end_test_case();
  sb::test_case("failed cholesky leaves remaining rows and upper triangle zero");
  {
    auto s = dynmat<f64>::identity(7);
    s.at(2, 0) = 0.5;
    s.at(2, 2) = 0;
    s.at(5, 2) = 1;
    const auto f = spd::chol(s);
    require_true(!f.spd && f.L.at(2, 0) == 0.5);
    for ( usize i = 0; i < 7; ++i )
      for ( usize j = 0; j < 7; ++j )
        if ( i > 2 || j > i ) require_true(f.L.at(i, j) == 0);
    require_true(!spd::chol(dynmat<f64>(3, 2)).spd);
  }
  sb::end_test_case();
  return 1;
}
