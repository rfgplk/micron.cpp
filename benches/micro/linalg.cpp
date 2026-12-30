//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/linalg.hpp"
#include "../../src/math/linalg/matfunc.hpp"
#include "../../src/math/linalg/pseudoinv.hpp"
#include "../../src/math/linalg/spd.hpp"
#include "../../src/math/rng/engines.hpp"
#include "../_math_bench.hpp"

namespace
{
using namespace micron::math::linalg;
namespace dc = micron::math::linalg::decomp;

struct inputs {
  micron::math::rng::splitmix64 g{ 0xd8129c36524fb807ULL };

  f64
  draw()
  {
    return (i32(g.next() >> 48) - 32768) * 0x1p-16;
  }

  template<typename Matrix>
  void
  symmetric(Matrix &a)
  {
    using F = typename Matrix::value_type;
    for ( usize i = 0; i < a.rows; ++i ) {
      for ( usize j = 0; j < i; ++j ) a.at(i, j) = a.at(j, i) = F(draw());
      a.at(i, i) = F(f64(a.rows) * 0.5 + 1 + draw());
    }
  }

  dynmat<f64>
  dense(usize rows, usize cols)
  {
    dynmat<f64> a(rows, cols);
    for ( usize i = 0; i < rows * cols; ++i ) a.data()[i] = draw();
    return a;
  }
};

template<typename Result, typename F>
[[gnu::always_inline]] inline f64
observe(const Result &result, F sample)
{
  asm volatile("" : : "m"(result) : "memory");
  return f64(sample);
}

struct suite {
  const char *filter;
  bool matched = false;

  template<class Fn>
  [[gnu::noinline]] void
  measure(const char *name, usize n, Fn run)
  {
    if ( filter ) {
      usize i = 0;
      while ( name[i] && name[i] == filter[i] ) ++i;
      if ( name[i] || filter[i] ) return;
      n *= 8;
    }
    matched = true;
    u64 times[7]{};
    i64 check = 0;
    for ( usize sample = 0; sample < 9; ++sample ) {
      f64 sum = 0;
      const u64 begin = math_bench::now();
      for ( usize i = 0; i < n; ++i ) {
        asm volatile("" : : : "memory");
        sum += run(i);
      }
      asm volatile("" : "+m"(sum));
      const u64 elapsed = math_bench::now() - begin;
      if ( !micron::math::ieee::is_finite(sum) ) __builtin_trap();
      const i64 value = i64(sum * 4096);
      if ( sample && value != check ) __builtin_trap();
      check = value;
      if ( sample >= 2 ) times[sample - 2] = elapsed;
    }
    micron::io::println(name, ",", n, ",", micron::math::median(times, times + 7) * 1000 / n, ",", check);
  }

  template<class F, usize N>
  void
  product(const char *name, usize n, inputs &in)
  {
    mat<F, N, N> a[4], b[4];
    for ( usize i = 0; i < 4; ++i ) {
      in.symmetric(a[i]);
      in.symmetric(b[i]);
    }
    measure(name, n, [&](usize i) {
      auto r = ops::gemm(a[i & 3], b[i & 3]);
      return observe(r, r.data[i % (N * N)]);
    });
  }

  void
  fixed(inputs &in)
  {
    product<f32, 4>("sgemm4", 16384, in);
    product<f64, 4>("gemm4", 8192, in);
    product<f64, 8>("gemm8", 2048, in);
    product<f64, 10>("gemm10", 1024, in);
    product<f32, 16>("sgemm16", 512, in);
    mat<f64, 4, 4> small[4];
    mat<f64, 8, 8> a[4];
    vec<f64, 8> v[4];
    mat<f64, 2, 2> pairs[64];
    for ( auto &m : pairs ) in.symmetric(m);
    for ( usize i = 0; i < 4; ++i ) {
      in.symmetric(small[i]);
      in.symmetric(a[i]);
      for ( usize j = 0; j < 8; ++j ) v[i].data[j] = in.draw();
    }
    measure("givens", 32768, [&](usize i) {
      auto r = dc::givens_rotation(pairs[i & 63].data[0] - 2, pairs[i & 63].data[1]);
      return observe(r, r.c);
    });
    measure("eigen2", 16384, [&](usize i) {
      auto r = dc::eigen_sym2(pairs[i & 63]);
      return observe(r, r.values.data[0]);
    });
    measure("inv4", 4096, [&](usize i) {
      auto r = ops::inv4(small[i & 3]);
      return observe(r, r.data[i & 15]);
    });
    measure("gemv8", 8192, [&](usize i) {
      auto r = ops::gemv(a[i & 3], v[i & 3]);
      return observe(r, r.data[i & 7]);
    });
    measure("left8", 4096, [&](usize i) {
      auto r = a[i & 3];
      dc::apply_householder_left(r, v[i & 3], f64(2), i & 3);
      return observe(r, r.data[i & 63]);
    });
    measure("right8", 4096, [&](usize i) {
      auto r = a[i & 3];
      dc::apply_householder_right(r, v[i & 3], f64(2), i & 3);
      return observe(r, r.data[i & 63]);
    });
    measure("lu8", 2048, [&](usize i) {
      auto r = dc::lu(a[i & 3]);
      return observe(r, r.U.data[63]);
    });
    measure("pivot8", 1024, [&](usize i) {
      auto r = dc::lu_pivot(a[i & 3]);
      return observe(r, r.LU.data[63]);
    });
    measure("full8", 1024, [&](usize i) {
      auto r = dc::lu_pivot_full(a[i & 3]);
      return observe(r, r.LU.data[63]);
    });
    measure("chol8", 2048, [&](usize i) {
      auto r = dc::chol(a[i & 3]);
      return observe(r, r.L.data[63]);
    });
    measure("inv8", 512, [&](usize i) {
      auto r = dc::inv(a[i & 3]);
      return observe(r, r.X.data[i & 63]);
    });
    measure("spd_inv8", 512, [&](usize i) {
      auto r = spd::inv_sympd(a[i & 3]);
      return observe(r, r.X.data[i & 63]);
    });
    measure("mgs8", 1024, [&](usize i) {
      auto r = dc::qr(a[i & 3]);
      return observe(r, r.R.data[63]);
    });
    measure("qr8", 512, [&](usize i) {
      auto r = dc::qr_householder(a[i & 3]);
      return observe(r, r.R.data[63]);
    });
    measure("hess8", 512, [&](usize i) {
      auto r = dc::hessenberg(a[i & 3]);
      return observe(r, r.H.data[63]);
    });
    measure("bidiag8", 256, [&](usize i) {
      auto r = dc::bidiagonalize(a[i & 3]);
      return observe(r, r.B.data[63]);
    });
    measure("expm8", 64, [&](usize i) {
      auto r = matfunc::expm(a[i & 3]);
      return observe(r, r.X.data[i & 63]);
    });
    measure("eigen8", 32, [&](usize i) {
      auto r = dc::eigen_sym(a[i & 3]);
      return observe(r, r.values.data[i & 7]);
    });
    measure("svd8", 32, [&](usize i) {
      auto r = dc::svd(a[i & 3]);
      return observe(r, r.S.data[i & 7]);
    });
    measure("norm8", 16384, [&](usize i) { return ops::norm(v[i & 3]); });
    measure("normalize8", 16384, [&](usize i) {
      auto r = ops::normalize(v[i & 3]);
      return observe(r, r.data[i & 7]);
    });
    vec<f32, 3> short_v[4]{};
    for ( usize i = 0; i < 4; ++i )
      for ( usize j = 0; j < 3; ++j ) short_v[i].data[j] = f32(v[i].data[j]);
    measure("normalize3f", 32768, [&](usize i) {
      auto r = ops::normalize(short_v[i & 3]);
      return observe(r, r.data[0]);
    });
  }

  void
  dynamic(inputs &in)
  {
    auto a = in.dense(32, 32);
    auto b = in.dense(32, 12);
    auto tall = in.dense(64, 16);
    auto big = in.dense(64, 64);
    dynmat<f64> s(32, 32), t(64, 64);
    in.symmetric(s);
    in.symmetric(t);
    measure("frobenius64", 64, [&](usize) { return frobenius_norm(big); });
    measure("norm1_64", 64, [&](usize) { return norm_p_mat(big, f64(1)); });
    measure("pivot32", 64, [&](usize i) {
      auto r = dc::lu_pivot(a);
      return observe(r, r.LU.at(i & 31, i & 31));
    });
    measure("pivot64", 16, [&](usize i) {
      auto r = dc::lu_pivot(big);
      return observe(r, r.LU.at(i & 63, i & 63));
    });
    measure("full32", 32, [&](usize i) {
      auto r = dc::lu_pivot_full(a);
      return observe(r, r.LU.at(i & 31, i & 31));
    });
    measure("inv32", 16, [&](usize i) {
      auto r = dc::inv(a);
      return observe(r, r.X.at(i & 31, 0));
    });
    measure("inv64", 4, [&](usize i) {
      auto r = dc::inv(big);
      return observe(r, r.X.at(i & 63, 0));
    });
    measure("solve32x12", 16, [&](usize i) {
      auto r = dc::solve(a, b, dc::solve_method::partial_lu);
      return observe(r, r.x.at(i & 31, 0));
    });
    measure("chol32", 64, [&](usize i) {
      auto r = spd::chol(s);
      return observe(r, r.L.at(i & 31, i & 31));
    });
    measure("chol64", 16, [&](usize i) {
      auto r = spd::chol(t);
      return observe(r, r.L.at(i & 63, i & 63));
    });
    measure("chol_pivot32", 32, [&](usize i) {
      auto r = spd::chol_pivot(s);
      return observe(r, r.L.at(r.perm[i & 31], i & 31));
    });
    measure("spd_inv32", 16, [&](usize i) {
      auto r = spd::inv_sympd(s);
      return observe(r, r.X.at(i & 31, 0));
    });
    measure("spd_inv64", 4, [&](usize i) {
      auto r = spd::inv_sympd(t);
      return observe(r, r.X.at(i & 63, 0));
    });
    measure("qr32", 16, [&](usize i) {
      auto r = dc::qr_householder(a);
      return observe(r, r.R.at(i & 31, i & 31));
    });
    measure("qr64x16", 8, [&](usize i) {
      auto r = dc::qr_householder(tall);
      return observe(r, r.R.at(i & 15, i & 15));
    });
    measure("colpiv32", 16, [&](usize i) {
      auto r = dc::qr_householder_colpiv(a);
      return observe(r, r.R.at(i & 31, i & 31));
    });
    measure("fullqr32", 16, [&](usize i) {
      auto r = dc::qr_householder_fullpiv(a);
      return observe(r, r.R.at(i & 31, i & 31));
    });
    measure("svd64x16", 4, [&](usize i) {
      auto r = pseudoinv::svd(tall);
      return observe(r, r.S[i & 15]);
    });
    const auto factors = dc::qr_householder_colpiv(a);
    measure("explicit_q32", 32, [&](usize i) {
      auto r = factors.Q.explicit_form();
      return observe(r, r.at(i & 31, 0));
    });
    auto p = in.dense(4, 4);
    dynmat<f64> out(128, 128);
    measure("kron", 32, [&](usize i) {
      if ( !kron(p, a, out) ) __builtin_trap();
      return observe(out, out.data()[i]);
    });
  }

  void
  banded(inputs &in)
  {
    constexpr usize n = 128;
    f64 a[n], b[n], c[n], d[n], rhs[n], ab[7 * n], work[7 * n];
    for ( usize i = 0; i < n; ++i ) {
      b[i] = 4;
      a[i] = in.draw();
      c[i] = in.draw();
      d[i] = in.draw();
      for ( usize j = 0; j < 7; ++j ) ab[j * n + i] = j == 3 ? 4 : in.draw();
    }
    measure("tridiag", 256, [&](usize i) {
      __builtin_memcpy(work, c, sizeof(c));
      __builtin_memcpy(rhs, d, sizeof(d));
      tridiag_solve(a, b, work, rhs, n);
      return observe(rhs, rhs[i & 127]);
    });
    usize width = 3;
    asm volatile("" : "+m"(width));
    measure("gband", 128, [&](usize i) {
      __builtin_memcpy(work, ab, sizeof(ab));
      __builtin_memcpy(rhs, d, sizeof(d));
      if ( !gband_lu_solve(work, width, width, n, rhs) ) __builtin_trap();
      return observe(rhs, rhs[i & 127]);
    });
  }
};
}      // namespace

int
main(int argc, char **argv)
{
  inputs in;
  suite bench{ argc > 1 ? argv[1] : nullptr };
  micron::io::println("case,items_per_sample,ps_per_item,checksum");
  bench.fixed(in);
  bench.dynamic(in);
  bench.banded(in);
  return bench.matched ? 0 : 2;
}
