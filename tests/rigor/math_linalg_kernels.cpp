//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/linalg.hpp"
#include "../../src/math/linalg/pseudoinv.hpp"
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
  sb::test_case("scaled householder reflectors preserve rank and reconstruct the input");
  for ( const f64 scale : { 0x1p600, 0x1p-600, 1.0 } ) {
    mat<f64, 2, 2> a{};
    a[0] = 3 * scale;
    a[1] = a[2] = 4 * scale;
    a[3] = -3 * scale;
    const auto fixed = dc::qr_householder(a);
    const auto b = dynmat<f64>::from(a);
    const auto dynamic = dc::qr_householder(b);
    require_true(dc::qr_householder_colpiv(a).rank == 2);
    require_true(dc::qr_householder_colpiv(b).rank == 2);
    require_true(fixed.R.at(1, 0) == 0 && dynamic.R.at(1, 0) == 0);
    for ( usize i = 0; i < 2; ++i )
      for ( usize j = 0; j < 2; ++j ) {
        f64 sum = 0, sum2 = 0, q = 0;
        for ( usize k = 0; k < 2; ++k ) {
          sum += fixed.Q.at(i, k) * fixed.R.at(k, j);
          sum2 += dynamic.Q.at(i, k) * dynamic.R.at(k, j);
          q += dynamic.Q.at(i, k) * dynamic.Q.at(j, k);
        }
        require_true(micron::math::fabs((sum - a.at(i, j)) / scale) < 1e-12);
        require_true(micron::math::fabs((sum2 - a.at(i, j)) / scale) < 1e-12);
        require_true(micron::math::fabs(q - f64(i == j)) < 1e-12);
      }
  }
  sb::end_test_case();
  sb::test_case("rectangular qr skips eliminated columns and preserves padding");
  for ( usize n = 1; n < 25; ++n ) {
    auto a = dynmat<f64>::with_ld(13, n, n + 1);
    for ( usize i = 0; i < a.rows; ++i ) {
      for ( usize j = 0; j < n; ++j ) a.at(i, j) = (i32(g.next() >> 48) - 32768) * 0x1p-15;
      a.data()[i * a.ld + n] = 987;
    }
    const auto qr = dc::qr_householder(a);
    for ( usize i = 0; i < a.rows; ++i ) {
      require_true(qr.R.data()[i * qr.R.ld + n] == 987);
      for ( usize j = 0; j < n; ++j ) {
        f64 sum = 0;
        for ( usize k = 0; k < a.rows; ++k ) sum += qr.Q.at(i, k) * qr.R.at(k, j);
        require_true(micron::math::fabs(sum - a.at(i, j)) < 1e-12);
      }
    }
  }
  sb::end_test_case();
  sb::test_case("symmetric eigenpairs stay aligned on diagonal and clustered spectra");
  for ( f64 scale : { 0x1p-600, 1.0, 0x1p600 } ) {
    for ( const auto &v : { mat<f64, 2, 2>{ 1, 0, 0, 4 }, mat<f64, 2, 2>{ 1, 1e-10, 1e-10, 1 }, mat<f64, 2, 2>{ 4, -2, -2, 3 },
                            mat<f64, 2, 2>{ 1, -2, -2, 3 } } ) {
      auto a = v;
      for ( usize i = 0; i < 4; ++i ) a.data[i] *= scale;
      const auto eig = dc::eigen_sym2(a);
      require_true(eig.values.data[0] >= eig.values.data[1]);
      for ( usize i = 0; i < 2; ++i )
        for ( usize j = 0; j < 2; ++j ) {
          const f64 av = v.at(i, 0) * eig.vectors.at(0, j) + v.at(i, 1) * eig.vectors.at(1, j);
          require_true(micron::math::fabs(av - eig.vectors.at(i, j) * (eig.values.data[j] / scale)) < 1e-13);
          const f64 vv = eig.vectors.at(0, i) * eig.vectors.at(0, j) + eig.vectors.at(1, i) * eig.vectors.at(1, j);
          require_true(micron::math::fabs(vv - f64(i == j)) < 1e-13);
        }
    }
  }
  sb::end_test_case();
  sb::test_case("jacobi svd reconstructs scaled tall and wide inputs with padding");
  for ( f64 scale : { 0x1p-600, 1.0, 0x1p600 } )
    for ( usize rows = 1; rows <= 16; ++rows ) {
      const usize cols = 7, count = rows < cols ? rows : cols;
      auto a = dynmat<f64>::with_ld(rows, cols, cols + 3);
      for ( usize i = 0; i < rows; ++i ) {
        for ( usize j = 0; j < cols; ++j ) a.at(i, j) = scale * (i32(g.next() >> 48) - 32768) * 0x1p-15;
        a.data()[i * a.ld + cols] = micron::math::ieee::qnan_v<f64>();
      }
      const auto s = pseudoinv::svd(a);
      require_true(s.converged && s.S.size() == count && s.U.rows == rows && s.V.rows == cols);
      for ( usize k = 1; k < count; ++k ) require_true(s.S[k - 1] >= s.S[k] && s.S[k] >= 0);
      for ( usize i = 0; i < rows; ++i )
        for ( usize j = 0; j < cols; ++j ) {
          f64 sum = 0;
          for ( usize k = 0; k < count; ++k ) sum += s.U.at(i, k) * (s.S[k] / scale) * s.V.at(j, k);
          require_true(micron::math::fabs(sum - a.at(i, j) / scale) < 1e-12);
        }
    }
  sb::end_test_case();
  sb::test_case("batched lu solves preserve independent response scales and column order");
  for ( usize n = 1; n <= 17; ++n ) {
    auto a = dynmat<f64>::with_ld(n, n, n + 3);
    auto b = dynmat<f64>::with_ld(n, 5, 8);
    const f64 scale[5]{ 0x1p-730, 0x1p-100, 1, 0x1p900, 0x1p350 };
    for ( usize i = 0; i < n; ++i ) {
      for ( usize j = 0; j < n; ++j ) a.at(i, j) = i + j + 1 == n ? n + 1 : (i32(g.next() >> 48) - 32768) * 0x1p-15;
      for ( usize j = 0; j < b.cols; ++j ) b.at(i, j) = scale[j] * (i32(g.next() >> 48) - 32768) * 0x1p-15;
    }
    const auto batch = dc::solve(a, b, dc::solve_method::partial_lu);
    int polls = 0;
    const auto single = dc::solve(a, b, dc::solve_method::partial_lu, [&] {
      ++polls;
      return false;
    });
    require_true(batch.status == dc::solve_status::ok && single.status == dc::solve_status::ok && polls == 7);
    for ( usize i = 0; i < n; ++i )
      for ( usize j = 0; j < b.cols; ++j ) {
        f64 sum = 0;
        for ( usize k = 0; k < n; ++k ) sum += a.at(i, k) * (batch.x.at(k, j) / scale[j]);
        require_true(micron::math::fabs(sum - b.at(i, j) / scale[j]) < 1e-12);
        require_true(micron::math::fabs((batch.x.at(i, j) - single.x.at(i, j)) / scale[j]) < 1e-12);
      }
    b.at(n - 1, 3) = micron::math::ieee::qnan_v<f64>();
    require_true(dc::solve(a, b, dc::solve_method::partial_lu).status == dc::solve_status::nonfinite);
  }
  sb::end_test_case();
  sb::test_case("norm and normalization survive squares outside the floating range");
  for ( f64 scale : { 0x1p600, 0x1p-600 } ) {
    const vec<f64, 4> v{ scale * 3, 0, scale * 4, 0 };
    const auto unit = ops::normalize(v);
    require_true(micron::math::fabs(ops::norm(v) / scale - 5) < 1e-14);
    require_true(micron::math::fabs(unit.data[0] - 0.6) < 1e-14 && micron::math::fabs(unit.data[2] - 0.8) < 1e-14);
  }
  for ( f32 scale : { 0x1p80f, 0x1p-80f } ) {
    const vec<f32, 3> v{ scale * 3, 0, scale * 4 };
    const auto unit = ops::normalize(v);
    require_true(micron::math::fabs(ops::norm(v) / scale - 5) < 1e-5f);
    require_true(micron::math::fabs(unit.data[0] - 0.6f) < 1e-5f && micron::math::fabs(unit.data[2] - 0.8f) < 1e-5f);
  }
  sb::end_test_case();
  sb::test_case("givens rotations annihilate the second component at both scale extremes");
  for ( f64 scale : { 0x1p600, 1.0, 0x1p-600 } )
    for ( int x = -4; x <= 4; ++x )
      for ( int y = -4; y <= 4; ++y ) {
        const auto rotation = dc::givens_rotation(x * scale, y * scale);
        const f64 c = rotation.c, s = rotation.s;
        require_true(micron::math::fabs(c * c + s * s - 1) < 1e-14);
        require_true(micron::math::fabs(c * y - s * x) < 1e-14 && c * x + s * y >= 0);
      }
  sb::end_test_case();
  sb::test_case("modified gram schmidt preserves scaled orthogonal columns");
  for ( f64 scale : { 0x1p600, 1.0, 0x1p-600 } ) {
    mat<f64, 8, 5> a{};
    for ( usize i = 0; i < 8; ++i )
      for ( usize j = 0; j < 5; ++j ) a.at(i, j) = scale * (i == j ? 8 : (i32(g.next() >> 48) - 32768) * 0x1p-15);
    const auto qr = dc::qr(a);
    for ( usize i = 0; i < 8; ++i )
      for ( usize j = 0; j < 5; ++j ) {
        f64 sum = 0;
        for ( usize k = 0; k < 5; ++k ) sum += qr.Q.at(i, k) * (qr.R.at(k, j) / scale);
        require_true(micron::math::fabs(sum - a.at(i, j) / scale) < 1e-12);
      }
    for ( usize i = 0; i < 5; ++i )
      for ( usize j = 0; j < 5; ++j ) {
        f64 sum = 0;
        for ( usize k = 0; k < 8; ++k ) sum += qr.Q.at(k, i) * qr.Q.at(k, j);
        require_true(micron::math::fabs(sum - f64(i == j)) < 1e-12);
      }
  }
  sb::end_test_case();
  return 1;
}
