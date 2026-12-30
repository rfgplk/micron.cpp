//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// inv<N>(A)
// solve<N>(A, b)
// det<N>(A)
// trace(A)
// kron(A, B): Kronecker product
// lstsq<R,C>(A, b): least-squares via QR
// pinv<R,C>(A): Moore–Penrose pseudoinverse
// condition_number(A): Frobenius
// frobenius_norm(A)
// norm_inf_mat(A): max row-sum
// norm_l1_mat(A): max col-sum
// norm_p_mat(A, p): entrywise p-norm

#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../blas/level1.hpp"
#include "../mk.hpp"
#include "decomp.hpp"
#include "ops.hpp"
#include "types.hpp"

namespace micron
{
namespace math
{
namespace linalg
{

template<arith_scalar T, usize N>
[[nodiscard, gnu::always_inline]] inline constexpr T
trace(const mat<T, N, N> &A) noexcept
{
  T s{ 0 };
  for ( usize i = 0; i < N; ++i ) s = s + A.data[i * N + i];
  return s;
}

template<ieee754_floating F, usize N>
[[nodiscard]] inline F
det(const mat<F, N, N> &A) noexcept
{
  // route through the pivoted LU
  return decomp::det<F, N>(A);
}

template<ieee754_floating F, usize N>
[[nodiscard]] inline vec<F, N>
solve(const mat<F, N, N> &A, const vec<F, N> &b) noexcept
{
  // partial-pivoting LU
  auto lu = decomp::lu_pivot<F, N>(A);
  vec<F, N> x = b;
  if ( lu.singular ) {
    for ( usize i = 0; i < N; ++i ) x.data[i] = ieee::qnan_v<F>();
    return x;
  }
  decomp::lu_solve<F, N>(lu, x);
  return x;
}

template<ieee754_floating F, usize N>
[[nodiscard]] inline mat<F, N, N>
inv(const mat<F, N, N> &A) noexcept
{
  // pivoted inverse
  auto r = decomp::inv<F, N>(A);
  if ( r.singular ) {
    mat<F, N, N> X = mat<F, N, N>::zero();
    for ( usize i = 0; i < N * N; ++i ) X.data[i] = ieee::qnan_v<F>();
    return X;
  }
  return r.X;
}

template<arith_scalar T, usize R1, usize C1, usize R2, usize C2>
[[nodiscard]] inline constexpr mat<T, R1 * R2, C1 * C2>
kron(const mat<T, R1, C1> &A, const mat<T, R2, C2> &B) noexcept
{
  mat<T, R1 * R2, C1 * C2> K = mat<T, R1 * R2, C1 * C2>::zero();
  for ( usize i = 0; i < R1; ++i ) {
    for ( usize j = 0; j < C1; ++j ) {
      const T a = A.data[i * C1 + j];
      for ( usize p = 0; p < R2; ++p ) {
        for ( usize q = 0; q < C2; ++q ) {
          K.data[(i * R2 + p) * (C1 * C2) + (j * C2 + q)] = a * B.data[p * C2 + q];
        }
      }
    }
  }
  return K;
}

// Dynamic matrices may have padding at the end of each row. Reject
// malformed strides and storage before addressing any element.
namespace detail
{
template<ieee754_floating F>
[[nodiscard]] inline bool
valid_storage(const dynmat<F> &a) noexcept
{
  return a.ld >= a.cols && (!a.rows || !a.cols || a.rows <= a.size() / a.ld);
}

template<ieee754_floating F>
[[nodiscard]] inline constexpr F
entry_norm(const F *data, usize rows, usize cols, usize stride, F p) noexcept
{
  if ( !ieee::is_finite(p) || p <= F(0) ) return ieee::qnan_v<F>();
  if ( !rows || !cols ) return F(0);
  if ( p == F(1) ) {
    F sum = F(0);
    for ( usize i = 0; i < rows; ++i ) sum += blas::level1::asum(data + i * stride, data + i * stride + cols);
    return sum;
  }
  if !consteval {
    if ( p == F(2) && stride == cols ) return blas::level1::nrm2(data, data + rows * cols);
  }
  // Scaling before taking powers keeps finite extremes representable.
  F scale = F(0);
  for ( usize i = 0; i < rows; ++i )
    for ( usize j = 0; j < cols; ++j ) {
      const auto x = mk::manip::fabs<F>(data[i * stride + j]);
      if ( ieee::is_nan(x) ) return x;
      if ( x > scale ) scale = x;
    }
  if ( scale == F(0) || !ieee::is_finite(scale) ) return scale;
  F sum = F(0);
  for ( usize i = 0; i < rows; ++i ) {
    const auto *row = data + i * stride;
    for ( usize j = 0; j < cols; ++j ) {
      const F ratio = mk::manip::fabs<F>(row[j]) / scale;
      sum = p == F(2) ? math::fma<F>(ratio, ratio, sum) : sum + mk::pow_ns::pow<F>(ratio, p);
    }
  }
  return scale * (p == F(2) ? mk::pow_ns::sqrt<F>(sum) : mk::pow_ns::pow<F>(sum, F(1) / p));
}
}      // namespace detail

template<ieee754_floating F>
[[nodiscard]] inline F
trace(const dynmat<F> &a) noexcept
{
  if ( a.rows != a.cols || !detail::valid_storage(a) ) return ieee::qnan_v<F>();
  F sum = F(0);
  for ( usize i = 0; i < a.rows; ++i ) sum += a.at(i, i);
  return sum;
}

// Write into caller-owned storage. Neither padding nor the destination
// changes on a shape or alias error.
template<ieee754_floating F>
[[nodiscard]] inline bool
kron(const dynmat<F> &a, const dynmat<F> &b, dynmat<F> &out) noexcept
{
  if ( &a == &out || &b == &out || !detail::valid_storage(a) || !detail::valid_storage(b) || !detail::valid_storage(out) ) return false;
  if ( (a.rows && b.rows > ~usize{ 0 } / a.rows) || (a.cols && b.cols > ~usize{ 0 } / a.cols) ) return false;
  if ( out.rows != a.rows * b.rows || out.cols != a.cols * b.cols ) return false;
  if ( !out.rows || !out.cols ) return true;
  for ( usize i = 0; i < a.rows; ++i )
    for ( usize r = 0; r < b.rows; ++r ) {
      const auto *row = b.data() + r * b.ld;
      F *__restrict__ dst = out.data() + (i * b.rows + r) * out.ld;
      for ( usize j = 0; j < a.cols; ++j ) {
        const F scale = a.at(i, j);
        for ( usize k = 0; k < b.cols; ++k ) dst[k] = scale * row[k];
        dst += b.cols;
      }
    }
  return true;
}

// norms

template<ieee754_floating F, usize R_, usize C_>
[[nodiscard, gnu::flatten]] inline constexpr F
frobenius_norm(const mat<F, R_, C_> &A) noexcept
{
  return detail::entry_norm<F>(A.data, R_, C_, C_, F(2));
}

template<ieee754_floating F, usize R_, usize C_>
[[nodiscard, gnu::flatten]] inline constexpr F
norm_inf_mat(const mat<F, R_, C_> &A) noexcept
{
  // ||A||_∞ = max row sum of |A_ij|
  F m = F(0);
  for ( usize i = 0; i < R_; ++i ) {
    F s = F(0);
    for ( usize j = 0; j < C_; ++j ) s = s + mk::manip::fabs<F>(A.data[i * C_ + j]);
    if ( s > m ) m = s;
  }
  return m;
}

template<ieee754_floating F, usize R_, usize C_>
[[nodiscard, gnu::flatten]] inline constexpr F
norm_l1_mat(const mat<F, R_, C_> &A) noexcept
{
  F m = F(0);
  for ( usize j = 0; j < C_; ++j ) {
    F s = F(0);
    for ( usize i = 0; i < R_; ++i ) s = s + mk::manip::fabs<F>(A.data[i * C_ + j]);
    if ( s > m ) m = s;
  }
  return m;
}

template<ieee754_floating F, usize R_, usize C_>
[[nodiscard, gnu::flatten]] inline constexpr F
norm_p_mat(const mat<F, R_, C_> &A, F p) noexcept
{
  return detail::entry_norm<F>(A.data, R_, C_, C_, p);
}

template<ieee754_floating F>
[[nodiscard]] inline F
norm_p_mat(const dynmat<F> &a, F p) noexcept
{
  if ( !detail::valid_storage(a) ) return ieee::qnan_v<F>();
  return detail::entry_norm<F>(a.data(), a.rows, a.cols, a.ld, p);
}

template<ieee754_floating F>
[[nodiscard]] inline F
frobenius_norm(const dynmat<F> &a) noexcept
{
  return norm_p_mat(a, F(2));
}

template<ieee754_floating F>
[[nodiscard]] inline F
norm_inf_mat(const dynmat<F> &a) noexcept
{
  if ( !detail::valid_storage(a) ) return ieee::qnan_v<F>();
  if ( !a.rows || !a.cols ) return F(0);
  F largest = F(0);
  for ( usize i = 0; i < a.rows; ++i ) {
    const auto *row = a.data() + i * a.ld;
    const auto total = blas::level1::asum(row, row + a.cols);
    if ( ieee::is_nan(total) ) return total;
    if ( total > largest ) largest = total;
  }
  return largest;
}

template<ieee754_floating F>
[[nodiscard]] inline F
norm_l1_mat(const dynmat<F> &a) noexcept
{
  if ( !detail::valid_storage(a) ) return ieee::qnan_v<F>();
  if ( !a.rows || !a.cols ) return F(0);
  F largest = F(0);
  for ( usize j = 0; j < a.cols; ++j ) {
    F sum = F(0);
    for ( usize i = 0; i < a.rows; ++i ) sum += mk::manip::fabs<F>(a.at(i, j));
    if ( ieee::is_nan(sum) ) return sum;
    if ( sum > largest ) largest = sum;
  }
  return largest;
}

template<ieee754_floating F, usize N>
[[nodiscard]] inline F
condition_number(const mat<F, N, N> &A) noexcept
{
  const F na = frobenius_norm(A);
  const auto Ai = decomp::inv<F, N>(A);      // pivoted
  if ( Ai.singular ) return ieee::inf_v<F>(0);
  return na * frobenius_norm(Ai.X);
}

template<ieee754_floating F, usize R_, usize C_>
  requires(R_ >= C_)
[[nodiscard]] inline vec<F, C_>
lstsq(const mat<F, R_, C_> &A, const vec<F, R_> &b) noexcept
{
  auto qr_d = decomp::qr<F, R_, C_>(A);
  vec<F, C_> y{};
  for ( usize j = 0; j < C_; ++j ) {
    F s = F(0);
    for ( usize i = 0; i < R_; ++i ) s = math::fma<F>(qr_d.Q.data[i * C_ + j], b.data[i], s);
    y.data[j] = s;
  }
  vec<F, C_> x{};
  for ( usize i = C_; i-- > 0; ) {
    F s = y.data[i];
    for ( usize k = i + 1; k < C_; ++k ) s = s - qr_d.R.data[i * C_ + k] * x.data[k];
    x.data[i] = s / qr_d.R.data[i * C_ + i];
  }
  return x;
}

template<ieee754_floating F, usize R_, usize C_>
  requires(R_ >= C_)
[[nodiscard]] inline mat<F, C_, R_>
pinv(const mat<F, R_, C_> &A) noexcept
{
  auto qr_d = decomp::qr<F, R_, C_>(A);
  mat<F, C_, C_> Rinv = mat<F, C_, C_>::zero();
  for ( usize j = 0; j < C_; ++j ) {
    for ( usize i = C_; i-- > 0; ) {
      F s = (i == j) ? F(1) : F(0);
      for ( usize k = i + 1; k < C_; ++k ) s = s - qr_d.R.data[i * C_ + k] * Rinv.data[k * C_ + j];
      Rinv.data[i * C_ + j] = s / qr_d.R.data[i * C_ + i];
    }
  }
  mat<F, C_, R_> P = mat<F, C_, R_>::zero();
  for ( usize i = 0; i < C_; ++i ) {
    for ( usize j = 0; j < R_; ++j ) {
      F s = F(0);
      for ( usize k = 0; k < C_; ++k ) s = math::fma<F>(Rinv.data[i * C_ + k], qr_d.Q.data[j * C_ + k], s);
      P.data[i * R_ + j] = s;
    }
  }
  return P;
}

};      // namespace linalg
};      // namespace math
};      // namespace micron
