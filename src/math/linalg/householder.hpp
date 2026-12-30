//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// Householder & Givens primitives
// & Hessenberg + tridiagonal + bidiagonal reducts

#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../bits/impl.hpp"
#include "../mk.hpp"
#include "../sqrt.hpp"
#include "ops.hpp"
#include "types.hpp"

namespace micron
{
namespace math
{
namespace linalg
{
namespace decomp
{

// H = I - beta * v * v**T
template<ieee754_floating F, usize N> struct householder_t {
  vec<F, N> v;
  F beta;
  usize k0;
};

namespace __impl_decomp
{
// NOTE: scale before forming the reflector so the squared norm stays representable
template<ieee754_floating F>
inline F
__reflector(const F *x, usize stride, usize n, usize k, F *v) noexcept
{
  F peak = F(0);
  for ( usize i = k; i < n; ++i ) {
    v[i] = x[i * stride];
    const F a = math::fabs(v[i]);
    if ( a > peak ) peak = a;
  }
  if ( !peak ) return F(0);
  if ( ieee::is_subnormal(peak) ) [[unlikely]] {
    for ( usize i = k; i < n; ++i ) v[i] /= peak;
  } else {
    const F inv = F(1) / peak;
    for ( usize i = k; i < n; ++i ) v[i] *= inv;
  }
  F sum = F(0);
  for ( usize i = k; i < n; ++i ) sum = math::fma<F>(v[i], v[i], sum);
  const F norm = math::hw::sqrt(sum);
  const F head = norm + math::fabs(v[k]);
  v[k] = v[k] >= F(0) ? head : -head;
  // NOTE: the squared length of the reflector is twice the norm times the head magnitude
  return F(1) / (norm * head);
}
}

template<ieee754_floating F, usize N>
[[nodiscard]] inline householder_t<F, N>
householder_reflector(const vec<F, N> &x, usize k0) noexcept
{
  householder_t<F, N> h{};
  h.k0 = k0;
  h.beta = __impl_decomp::__reflector(x.data, 1, N, k0, h.v.data);
  return h;
}

template<ieee754_floating F, usize R, usize C>
inline void
apply_householder_left(mat<F, R, C> &A, const vec<F, R> &v, F beta, usize k0) noexcept
{
  if ( beta == F(0) ) return;
  F w[C];
  for ( usize j = 0; j < C; ++j ) w[j] = F(0);
  for ( usize i = k0; i < R; ++i ) {
    F vi = v.data[i];
    F *__restrict__ row = A.data + i * C;
    for ( usize j = 0; j < C; ++j ) w[j] = math::fma<F>(vi, row[j], w[j]);
  }
  for ( usize i = k0; i < R; ++i ) {
    F vi = v.data[i];
    F bvi = beta * vi;
    F *__restrict__ row = A.data + i * C;
    for ( usize j = 0; j < C; ++j ) row[j] -= bvi * w[j];
  }
}

template<ieee754_floating F, usize R, usize C>
inline void
apply_householder_right(mat<F, R, C> &A, const vec<F, C> &v, F beta, usize k0) noexcept
{
  if ( beta == F(0) ) return;
  constexpr usize group = R % 4 == 0 && C >= 4 ? 4 : 1;
  for ( usize i = 0; i < R; i += group ) {
    F acc[group]{};
    for ( usize j = k0; j < C; ++j ) {
      for ( usize r = 0; r < group; ++r ) acc[r] = math::fma<F>(A.data[(i + r) * C + j], v.data[j], acc[r]);
    }
    for ( usize r = 0; r < group; ++r ) {
      const F bwi = beta * acc[r];
      F *row = A.data + (i + r) * C;
      for ( usize j = k0; j < C; ++j ) row[j] -= bwi * v.data[j];
    }
  }
}

template<ieee754_floating F> struct givens_t {
  F c;
  F s;
};

template<ieee754_floating F>
[[nodiscard]] inline givens_t<F>
givens_rotation(F a, F b) noexcept
{
  givens_t<F> g{};
  if ( b == F(0) ) {
    g.c = (a >= F(0)) ? F(1) : F(-1);
    g.s = F(0);
    return g;
  }
  if ( a == F(0) ) {
    g.c = F(0);
    g.s = (b >= F(0)) ? F(1) : F(-1);
    return g;
  }
  const F square = math::fma<F>(a, a, b * b);
  if ( ieee::is_normal(square) ) [[likely]] {
    const F inv = F(1) / math::hw::sqrt(square);
    return { a * inv, b * inv };
  }
  const bool swap = math::fabs(b) > math::fabs(a);
  const F major = swap ? b : a;
  const F minor = swap ? a : b;
  const F t = minor / major;
  const F u = math::hw::sqrt(F(1) + t * t);
  const F c = (major < F(0) ? F(-1) : F(1)) / u;
  const F s = c * t;
  g.c = swap ? s : c;
  g.s = swap ? c : s;
  return g;
}

// A = Q * H * Q**T
template<ieee754_floating F, usize N> struct hess_result {
  mat<F, N, N> H;
  mat<F, N, N> Q;
};

template<ieee754_floating F, usize N>
[[nodiscard]] inline hess_result<F, N>
hessenberg(const mat<F, N, N> &A) noexcept
{
  hess_result<F, N> r{ A, mat<F, N, N>::identity() };
  if constexpr ( N <= 2 ) return r;

  for ( usize k = 0; k + 2 < N; ++k ) {
    vec<F, N> x{};
    for ( usize i = 0; i < N; ++i ) x.data[i] = F(0);
    for ( usize i = k + 1; i < N; ++i ) x.data[i] = r.H.data[i * N + k];
    auto h = householder_reflector<F, N>(x, k + 1);
    if ( h.beta == F(0) ) continue;
    apply_householder_left<F, N, N>(r.H, h.v, h.beta, k + 1);
    apply_householder_right<F, N, N>(r.H, h.v, h.beta, k + 1);
    apply_householder_right<F, N, N>(r.Q, h.v, h.beta, k + 1);
    for ( usize i = k + 2; i < N; ++i ) r.H.data[i * N + k] = F(0);
  }
  return r;
}

template<ieee754_floating F, usize N> struct tridiag_result {
  vec<F, N> diag;
  vec<F, N> subdiag;      // subdiag[0..N-2] valid; subdiag[N-1] unused
  mat<F, N, N> Q;
};

template<ieee754_floating F, usize N>
[[nodiscard]] inline tridiag_result<F, N>
tridiagonalize_sym(const mat<F, N, N> &A) noexcept
{
  auto h = hessenberg<F, N>(A);
  tridiag_result<F, N> r{};
  for ( usize i = 0; i < N; ++i ) r.diag.data[i] = h.H.data[i * N + i];
  for ( usize i = 0; i + 1 < N; ++i ) r.subdiag.data[i] = h.H.data[(i + 1) * N + i];
  if constexpr ( N >= 1 ) r.subdiag.data[N - 1] = F(0);
  r.Q = h.Q;
  return r;
}

// A = U * B * V**T
template<ieee754_floating F, usize R_, usize C_> struct bidiag_result {
  mat<F, R_, C_> B;
  mat<F, R_, R_> U;
  mat<F, C_, C_> V;
};

template<ieee754_floating F, usize R_, usize C_>
[[nodiscard]] inline bidiag_result<F, R_, C_>
bidiagonalize(const mat<F, R_, C_> &A) noexcept
{
  bidiag_result<F, R_, C_> r{ A, mat<F, R_, R_>::identity(), mat<F, C_, C_>::identity() };
  constexpr usize K = (R_ < C_) ? R_ : C_;
  for ( usize k = 0; k < K; ++k ) {
    {
      vec<F, R_> x{};
      for ( usize i = 0; i < R_; ++i ) x.data[i] = F(0);
      for ( usize i = k; i < R_; ++i ) x.data[i] = r.B.data[i * C_ + k];
      auto h = householder_reflector<F, R_>(x, k);
      if ( h.beta != F(0) ) {
        apply_householder_left<F, R_, C_>(r.B, h.v, h.beta, k);
        apply_householder_right<F, R_, R_>(r.U, h.v, h.beta, k);
        for ( usize i = k + 1; i < R_; ++i ) r.B.data[i * C_ + k] = F(0);
      }
    }
    if ( k + 2 <= C_ ) {
      vec<F, C_> y{};
      for ( usize j = 0; j < C_; ++j ) y.data[j] = F(0);
      for ( usize j = k + 1; j < C_; ++j ) y.data[j] = r.B.data[k * C_ + j];
      auto h = householder_reflector<F, C_>(y, k + 1);
      if ( h.beta != F(0) ) {
        apply_householder_right<F, R_, C_>(r.B, h.v, h.beta, k + 1);
        apply_householder_right<F, C_, C_>(r.V, h.v, h.beta, k + 1);
        for ( usize j = k + 2; j < C_; ++j ) r.B.data[k * C_ + j] = F(0);
      }
    }
  }
  return r;
}

namespace __impl_decomp
{

template<ieee754_floating F>
inline void
__left(F *__restrict__ a, usize rows, usize cols, usize ld, const F *__restrict__ v, F beta, usize k, F *__restrict__ w) noexcept
{
  if ( !beta || !cols || k >= rows ) return;
  for ( usize j = 0; j < cols; ++j ) w[j] = F(0);
  for ( usize i = k; i < rows; ++i ) {
    const F vi = v[i];
    const F *row = a + i * ld;
    for ( usize j = 0; j < cols; ++j ) w[j] = math::fma<F>(vi, row[j], w[j]);
  }
  for ( usize i = k; i < rows; ++i ) {
    const F bvi = beta * v[i];
    F *row = a + i * ld;
    for ( usize j = 0; j < cols; ++j ) row[j] -= bvi * w[j];
  }
}

template<ieee754_floating F>
inline void
apply_householder_right_dyn(F *__restrict__ A, usize R, usize C, usize ld_A, const F *v, F beta, usize k0) noexcept
{
  if ( !beta || k0 >= C ) return;
  for ( usize i = 0; i < R; ++i ) {
    F *row = A + i * ld_A;
    F acc = F(0);
    for ( usize j = k0; j < C; ++j ) acc = math::fma<F>(row[j], v[j], acc);
    const F bwi = beta * acc;
    for ( usize j = k0; j < C; ++j ) row[j] -= bwi * v[j];
  }
}

};      // namespace __impl_decomp

};      // namespace decomp
};      // namespace linalg
};      // namespace math
};      // namespace micron
