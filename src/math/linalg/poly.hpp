//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// univariate polynomial utilities
//
//  polyval(c, x):  Horner evaluation
//  polyder(c):  coefficient-wise derivative
//  polyint(c, k0):  antiderivative with integration constant
//  polyfit(x, y, deg): least-squares fit via QR of the Vandermonde
//  roots(c): roots via companion-matrix eigenvalues

#include "../../concepts.hpp"
#include "../../type_traits.hpp"
#include "../../types.hpp"
#include "../../vector/vector.hpp"
#include "../mk.hpp"
#include "decomp.hpp"
#include "decomp_ext.hpp"
#include "system.hpp"
#include "types.hpp"

namespace micron
{
namespace math
{
namespace linalg
{
namespace poly
{

// Horner evaluation
template<ieee754_floating F>
[[nodiscard, gnu::flatten]] inline F
polyval(const dynvec<F> &c, micron::__type_identity_t<F> x) noexcept
{
  const usize N = c.size();
  if ( N == 0 ) return F(0);
  const F *__restrict__ p = c.data();
  const F *__restrict__ end = p + N;
  F acc = *p++;
  while ( p != end ) acc = math::fma<F>(acc, F(x), *p++);
  return acc;
}

template<ieee754_floating F>
[[nodiscard, gnu::flatten]] inline F
polyval(const F *c, usize n, micron::__type_identity_t<F> x) noexcept
{
  if ( n == 0 ) return F(0);
  const F *__restrict__ p = c;
  const F *__restrict__ end = p + n;
  F acc = *p++;
  while ( p != end ) acc = math::fma<F>(acc, F(x), *p++);
  return acc;
}

// derivative of c (high2low)
template<ieee754_floating F>
[[nodiscard]] inline dynvec<F>
polyder(const dynvec<F> &c) noexcept
{
  const usize N = c.size();
  if ( N <= 1 ) return dynvec<F>::zero(0);
  dynvec<F> r(N - 1);
  const F *__restrict__ src = c.data();
  F *__restrict__ dst = r.data();
  const usize deg = N - 1;
  for ( usize i = 0; i < deg; ++i ) *dst++ = F(deg - i) * *src++;
  return r;
}

// antiderivative with constatn k0
template<ieee754_floating F>
[[nodiscard]] inline dynvec<F>
polyint(const dynvec<F> &c, micron::__type_identity_t<F> k0 = F(0)) noexcept
{
  const usize N = c.size();
  dynvec<F> r(N + 1);
  const F *__restrict__ src = c.data();
  F *__restrict__ dst = r.data();
  const usize new_deg = N;
  for ( usize i = 0; i < N; ++i ) *dst++ = *src++ / F(new_deg - i);
  *dst = k0;
  return r;
}

// least squares polynomial fit
__micron_math_precise_begin template<ieee754_floating F>
[[nodiscard]] inline dynvec<F>
polyfit(const dynvec<F> &x, const dynvec<F> &y, usize deg) noexcept
{
  [[maybe_unused]] const math::__impl::gradual_underflow fp{};
  using mkbits::manip::ilogb;
  using mkbits::manip::scalbn;
  const usize n = x.size();
  // Empty output denotes invalid dimensions, deficient numerical rank or
  // coefficients that cannot be represented in the original units.
  if ( !n || n != y.size() || deg >= n || deg + 1 > (~usize{ 0 } / sizeof(F)) / n ) return dynvec<F>::zero(0);
  const usize m = deg + 1;
  F xmax = 0, ymax = 0;
  for ( usize i = 0; i < n; ++i ) {
    if ( !ieee::is_finite(x[i]) || !ieee::is_finite(y[i]) ) return dynvec<F>::zero(0);
    if ( math::fabs(x[i]) > xmax ) xmax = math::fabs(x[i]);
    if ( math::fabs(y[i]) > ymax ) ymax = math::fabs(y[i]);
  }
  // Scaling before forming powers avoids overflowing the Vandermonde
  // matrix. Column-pivoted QR stores only the short reflector sequence.
  const int xe = xmax ? ilogb(xmax) + 1 : 0, ye = ymax ? ilogb(ymax) : 0;
  dynmat<F> design(n, m), response(n, 1);
  for ( usize i = 0; i < n; ++i ) {
    const F t = scalbn(x[i], -xe);
    response.at(i, 0) = scalbn(y[i], -ye);
    if ( !response.at(i, 0) && y[i] ) return dynvec<F>::zero(0);
    design.at(i, deg) = F(1);
    for ( usize j = deg; j; --j ) design.at(i, j - 1) = t * design.at(i, j);
  }
  const auto solved = decomp::solve(micron::move(design), response, decomp::solve_method::column_qr, [] { return false; });
  if ( solved.status != decomp::solve_status::ok || solved.rank != m ) return dynvec<F>::zero(0);
  dynvec<F> c(m);
  for ( usize j = 0; j < m; ++j ) {
    const F value = solved.x.at(j, 0);
    if ( !value ) {
      c[j] = F(0);
      continue;
    }
    const i64 exponent = i64(ye) - i64(xe) * i64(deg - j);
    if ( exponent < -4096 || exponent > 4096 ) return dynvec<F>::zero(0);
    c[j] = scalbn(value, int(exponent));
    if ( !c[j] || !ieee::is_finite(c[j]) ) return dynvec<F>::zero(0);
  }
  return c;
}

__micron_math_precise_end

    // roots of a polynomial via the Frobenius companion matrix
    template<ieee754_floating F>
    struct roots_result {
  dynvec<F> re;
  dynvec<F> im;
  bool converged;
};

namespace __impl_poly
{

template<ieee754_floating F, usize N>
[[nodiscard]] inline mat<F, N, N>
companion_fixed(const F *a) noexcept
{
  mat<F, N, N> C = mat<F, N, N>::zero();
  if constexpr ( N >= 2 ) {
    for ( usize i = 1; i < N; ++i ) C.data[i * N + (i - 1)] = F(1);
  }
  for ( usize i = 0; i < N; ++i ) C.data[i * N + (N - 1)] = -a[i];
  return C;
}

template<ieee754_floating F, usize N>
inline bool
fixed_companion_eigen(const F *a, F *re, F *im) noexcept
{
  if constexpr ( N == 1 ) {
    re[0] = -a[0];
    im[0] = F(0);
    return true;
  } else {
    auto C = companion_fixed<F, N>(a);
    auto er = decomp::eigen<F, N>(C);
    F *__restrict__ rep = re;
    F *__restrict__ imp = im;
    const F *__restrict__ vre = er.values_re.data;
    const F *__restrict__ vim = er.values_im.data;
    for ( usize i = 0; i < N; ++i ) {
      rep[i] = vre[i];
      imp[i] = vim[i];
    }
    return er.converged;
  }
}

template<ieee754_floating F>
inline bool
dispatch_fixed_companion_eigen(usize n, const F *a, F *re, F *im) noexcept
{
  switch ( n ) {
  case 1:
    return fixed_companion_eigen<F, 1>(a, re, im);
  case 2:
    return fixed_companion_eigen<F, 2>(a, re, im);
  case 3:
    return fixed_companion_eigen<F, 3>(a, re, im);
  case 4:
    return fixed_companion_eigen<F, 4>(a, re, im);
  case 5:
    return fixed_companion_eigen<F, 5>(a, re, im);
  case 6:
    return fixed_companion_eigen<F, 6>(a, re, im);
  case 7:
    return fixed_companion_eigen<F, 7>(a, re, im);
  case 8:
    return fixed_companion_eigen<F, 8>(a, re, im);
  case 9:
    return fixed_companion_eigen<F, 9>(a, re, im);
  case 10:
    return fixed_companion_eigen<F, 10>(a, re, im);
  case 11:
    return fixed_companion_eigen<F, 11>(a, re, im);
  default:
    return false;
  }
}

};      // namespace __impl_poly

__micron_math_precise_begin template<ieee754_floating F>
[[nodiscard]] inline roots_result<F>
roots(const dynvec<F> &c) noexcept
{
  [[maybe_unused]] const math::__impl::gradual_underflow fp{};
  usize lead = 0;
  while ( lead < c.size() && c[lead] == F(0) ) ++lead;
  const usize n_eff = (c.size() > lead) ? (c.size() - lead - 1) : 0;
  if ( n_eff > 11 ) return { dynvec<F>::zero(0), dynvec<F>::zero(0), false };
  roots_result<F> r{ dynvec<F>(n_eff), dynvec<F>(n_eff), true };
  for ( usize i = lead; i < c.size(); ++i )
    if ( !ieee::is_finite(c[i]) ) {
      r.converged = false;
      return r;
    }
  if ( n_eff == 0 ) return r;
  const F *cp = c.data() + lead;
  if ( n_eff == 2 ) {
    using mkbits::manip::ilogb;
    using mkbits::manip::scalbn;
    const F a = cp[0], b = cp[1], d = cp[2];
    r.im[0] = r.im[1] = F(0);
    if ( d == F(0) ) {
      r.re[0] = -b / a;
      r.re[1] = F(0);
    } else {
      // Express b and sqrt(|a*d|) on a common scale. This preserves the
      // smaller root even when the ratio of the two roots overflows.
      const int ea = ilogb(math::fabs(a)), ed = ilogb(math::fabs(d));
      int e = (ea + ed) / 2;
      if ( b && ilogb(math::fabs(b)) > e ) e = ilogb(math::fabs(b));
      const F an = scalbn(a, -ea), bn = scalbn(b, -e), dn = scalbn(d, -ed);
      const F reduced = scalbn(dn, ea + ed - 2 * e);
      const F product = an * reduced;
      const F disc = math::fma<F>(bn, bn, -F(4) * product) - F(4) * math::fma<F>(an, reduced, -product);
      if ( disc < F(0) ) {
        r.re[0] = r.re[1] = scalbn(-F(0.5) * bn / an, e - ea);
        r.im[0] = scalbn(F(0.5) * math::fsqrt(-disc) / math::fabs(an), e - ea);
        r.im[1] = -r.im[0];
      } else {
        const F root = math::fsqrt(disc);
        const F q = -F(0.5) * (bn < F(0) ? bn - root : bn + root);
        r.re[0] = scalbn(q / an, e - ea);
        r.re[1] = scalbn(dn / q, ed - e);
      }
    }
  } else {
    F coefficients[11]{};
    for ( usize k = 0; k < n_eff; ++k ) {
      coefficients[k] = cp[n_eff - k] / cp[0];
      if ( !ieee::is_finite(coefficients[k]) || (!coefficients[k] && cp[n_eff - k]) ) {
        r.converged = false;
        return r;
      }
    }
    r.converged = __impl_poly::dispatch_fixed_companion_eigen<F>(n_eff, coefficients, r.re.data(), r.im.data());
  }
  for ( usize i = 0; i < n_eff; ++i )
    if ( !ieee::is_finite(r.re[i]) || !ieee::is_finite(r.im[i]) ) r.converged = false;
  return r;
}

__micron_math_precise_end

};      // namespace poly
};      // namespace linalg
};      // namespace math
};      // namespace micron
