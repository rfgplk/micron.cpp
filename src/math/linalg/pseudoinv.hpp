//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// Moore-Penrose pseudoinverse and the sing val decomp derived utilities
//  pinv(A, tol): A+; Moore-Penrose pseudoinverse via thin SVD
//  rank(A, tol): numerical rank
//  null(A, tol): orthonormal basis of the null space
//  orth(A, tol): orthonormal basis of the column space

#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../../vector/vector.hpp"
#include "../constants.hpp"
#include "../mk.hpp"
#include "../sqrt.hpp"
#include "decomp.hpp"
#include "decomp_ext.hpp"
#include "ops.hpp"
#include "types.hpp"

namespace micron
{
namespace math
{
namespace linalg
{
namespace pseudoinv
{

template<ieee754_floating F> struct svd_result_dyn {
  dynmat<F> U;      // rows × rows (full)
  dynvec<F> S;      // length min(rows, cols)
  dynmat<F> V;      // cols × cols
  bool converged;
};

template<ieee754_floating F>
[[nodiscard]] inline svd_result_dyn<F>
svd(const dynmat<F> &A) noexcept
{
  const usize R = A.rows;
  const usize C = A.cols;
  if ( R < C ) {
    svd_result_dyn<F> r{ dynmat<F>::identity(R), dynvec<F>(R), dynmat<F>::zero(C, C), false };
    dynmat<F> w(R, C);
    for ( usize i = 0; i < R; ++i )
      for ( usize j = 0; j < C; ++j ) w.at(i, j) = A.at(i, j);
    r.converged = decomp::detail::__jacobi_svd(w.data(), r.U.data(), r.V.data(), r.S.data(), C, R);
    return r;
  }
  svd_result_dyn<F> r{ dynmat<F>::zero(R, R), dynvec<F>(C), dynmat<F>::identity(C), false };
  dynmat<F> w(C, R);
  for ( usize i = 0; i < R; ++i )
    for ( usize j = 0; j < C; ++j ) w.at(j, i) = A.at(i, j);
  r.converged = decomp::detail::__jacobi_svd(w.data(), r.V.data(), r.U.data(), r.S.data(), R, C);
  return r;
}

template<ieee754_floating F, usize R_, usize C_>
  requires(R_ >= C_)
[[nodiscard]] inline mat<F, C_, R_>
pinv(const mat<F, R_, C_> &A, F tol = F(0)) noexcept
{
  auto s = decomp::svd<F, R_, C_>(A);
  // determine effective tolerance
  F smax = F(0);
  constexpr usize K = (R_ < C_) ? R_ : C_;
  for ( usize i = 0; i < K; ++i )
    if ( s.S.data[i] > smax ) smax = s.S.data[i];
  F use_tol = (tol > F(0)) ? tol : F((R_ > C_) ? R_ : C_) * smax * default_eps<F>();

  // inverse singular values
  F sinv[K];
  for ( usize i = 0; i < K; ++i ) sinv[i] = (s.S.data[i] > use_tol) ? F(1) / s.S.data[i] : F(0);

  mat<F, C_, R_> P{};
  for ( usize i = 0; i < C_; ++i ) {
    for ( usize j = 0; j < R_; ++j ) {
      F acc = F(0);
      for ( usize k = 0; k < K; ++k ) acc = math::fma<F>(s.V.data[i * C_ + k] * sinv[k], s.U.data[j * R_ + k], acc);
      P.data[i * R_ + j] = acc;
    }
  }
  return P;
}

template<ieee754_floating F>
[[nodiscard]] inline dynmat<F>
pinv(const dynmat<F> &A, F tol = F(0)) noexcept
{
  if ( A.rows < A.cols ) {
    dynmat<F> At(A.cols, A.rows);
    for ( usize i = 0; i < A.rows; ++i )
      for ( usize j = 0; j < A.cols; ++j ) At.at(j, i) = A.at(i, j);
    auto Pt = pinv<F>(At, tol);
    dynmat<F> P(A.cols, A.rows);
    for ( usize i = 0; i < Pt.rows; ++i )
      for ( usize j = 0; j < Pt.cols; ++j ) P.at(j, i) = Pt.at(i, j);
    return P;
  }
  auto s = svd<F>(A);
  const usize R = A.rows;
  const usize C = A.cols;
  const usize K = (R < C) ? R : C;
  F smax = F(0);
  for ( usize i = 0; i < K; ++i )
    if ( s.S[i] > smax ) smax = s.S[i];
  F use_tol = (tol > F(0)) ? tol : F((R > C) ? R : C) * smax * default_eps<F>();

  micron::vector<F, micron::allocator_serial<>, false> sinv(K);
  F *__restrict__ sinv_p = sinv.data();
  for ( usize i = 0; i < K; ++i ) sinv_p[i] = (s.S[i] > use_tol) ? F(1) / s.S[i] : F(0);

  dynmat<F> P(C, R, F(0));
  F *__restrict__ Pp = P.data();
  const usize ld_P = P.ld;
  const F *__restrict__ Vd = s.V.data();
  const F *__restrict__ Ud = s.U.data();
  const usize ld_V = s.V.ld;
  const usize ld_U = s.U.ld;
  for ( usize i = 0; i < C; ++i ) {
    const F *__restrict__ vrow = Vd + i * ld_V;
    F *__restrict__ prow = Pp + i * ld_P;
    for ( usize j = 0; j < R; ++j ) {
      const F *__restrict__ urow = Ud + j * ld_U;
      F acc = F(0);
      for ( usize k = 0; k < K; ++k ) acc = math::fma<F>(vrow[k] * sinv_p[k], urow[k], acc);
      prow[j] = acc;
    }
  }
  return P;
}

template<ieee754_floating F, usize R_, usize C_>
  requires(R_ >= C_)
[[nodiscard]] inline usize
rank(const mat<F, R_, C_> &A, F tol = F(0)) noexcept
{
  auto s = decomp::svd<F, R_, C_>(A);
  constexpr usize K = (R_ < C_) ? R_ : C_;
  F smax = F(0);
  for ( usize i = 0; i < K; ++i )
    if ( s.S.data[i] > smax ) smax = s.S.data[i];
  F use_tol = (tol > F(0)) ? tol : F((R_ > C_) ? R_ : C_) * smax * default_eps<F>();
  usize rk = 0;
  for ( usize i = 0; i < K; ++i )
    if ( s.S.data[i] > use_tol ) ++rk;
  return rk;
}

template<ieee754_floating F>
[[nodiscard]] inline usize
rank(const dynmat<F> &A, F tol = F(0)) noexcept
{
  if ( A.rows < A.cols ) {
    dynmat<F> At(A.cols, A.rows);
    for ( usize i = 0; i < A.rows; ++i )
      for ( usize j = 0; j < A.cols; ++j ) At.at(j, i) = A.at(i, j);
    return rank<F>(At, tol);
  }
  auto s = svd<F>(A);
  const usize K = (A.rows < A.cols) ? A.rows : A.cols;
  F smax = F(0);
  for ( usize i = 0; i < K; ++i )
    if ( s.S[i] > smax ) smax = s.S[i];
  F use_tol = (tol > F(0)) ? tol : F((A.rows > A.cols) ? A.rows : A.cols) * smax * default_eps<F>();
  usize rk = 0;
  for ( usize i = 0; i < K; ++i )
    if ( s.S[i] > use_tol ) ++rk;
  return rk;
}

template<ieee754_floating F>
[[nodiscard]] inline dynmat<F>
orth(const dynmat<F> &A, F tol = F(0)) noexcept
{
  if ( A.rows < A.cols ) {
    dynmat<F> At(A.cols, A.rows);
    for ( usize i = 0; i < A.rows; ++i )
      for ( usize j = 0; j < A.cols; ++j ) At.at(j, i) = A.at(i, j);
    auto s = svd<F>(At);
    F smax = F(0);
    for ( usize i = 0; i < s.S.size(); ++i )
      if ( s.S[i] > smax ) smax = s.S[i];
    F use_tol = (tol > F(0)) ? tol : F((A.rows > A.cols) ? A.rows : A.cols) * smax * default_eps<F>();
    usize rk = 0;
    for ( usize i = 0; i < s.S.size(); ++i )
      if ( s.S[i] > use_tol ) ++rk;
    dynmat<F> O(A.rows, rk);
    for ( usize i = 0; i < A.rows; ++i )
      for ( usize j = 0; j < rk; ++j ) O.at(i, j) = s.V.at(i, j);
    return O;
  }
  auto s = svd<F>(A);
  const usize K = (A.rows < A.cols) ? A.rows : A.cols;
  F smax = F(0);
  for ( usize i = 0; i < K; ++i )
    if ( s.S[i] > smax ) smax = s.S[i];
  F use_tol = (tol > F(0)) ? tol : F((A.rows > A.cols) ? A.rows : A.cols) * smax * default_eps<F>();
  usize rk = 0;
  for ( usize i = 0; i < K; ++i )
    if ( s.S[i] > use_tol ) ++rk;
  dynmat<F> O(A.rows, rk);
  for ( usize i = 0; i < A.rows; ++i )
    for ( usize j = 0; j < rk; ++j ) O.at(i, j) = s.U.at(i, j);
  return O;
}

template<ieee754_floating F>
[[nodiscard]] inline dynmat<F>
null(const dynmat<F> &A, F tol = F(0)) noexcept
{
  if ( A.rows < A.cols ) {
    dynmat<F> Ap(A.cols, A.cols, F(0));
    for ( usize i = 0; i < A.rows; ++i )
      for ( usize j = 0; j < A.cols; ++j ) Ap.at(i, j) = A.at(i, j);
    return null<F>(Ap, tol);
  }
  auto s = svd<F>(A);
  const usize K = (A.rows < A.cols) ? A.rows : A.cols;
  F smax = F(0);
  for ( usize i = 0; i < K; ++i )
    if ( s.S[i] > smax ) smax = s.S[i];
  F use_tol = (tol > F(0)) ? tol : F((A.rows > A.cols) ? A.rows : A.cols) * smax * default_eps<F>();
  usize rk = 0;
  for ( usize i = 0; i < K; ++i )
    if ( s.S[i] > use_tol ) ++rk;
  const usize ns = A.cols - rk;
  dynmat<F> N(A.cols, ns);
  for ( usize i = 0; i < A.cols; ++i )
    for ( usize j = 0; j < ns; ++j ) N.at(i, j) = s.V.at(i, rk + j);
  return N;
}

};      // namespace pseudoinv
};      // namespace linalg
};      // namespace math
};      // namespace micron
