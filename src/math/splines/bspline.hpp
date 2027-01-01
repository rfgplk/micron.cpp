//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// B-splines of arbitrary degree
// (uses De Boors algorithm)

#include "../../concepts.hpp"
#include "../../slice.hpp"
#include "../../types.hpp"
#include "../../vector/vector.hpp"
#include "../bits/impl.hpp"
#include "../ieee.hpp"
#include "../linalg/banded.hpp"
#include "bits/impl.hpp"
#include "bits/kernels.hpp"
#include "concepts.hpp"
#include "tags.hpp"

namespace micron
{
namespace math
{
namespace splines
{

inline constexpr u32 bspline_max_degree = 16;

template<ieee754_floating F> struct bspline {
  u32 degree{ 0 };
  vector<F> knots;      // size = n_ctrl + degree + 1
  vector<F> ctrl;       // n_ctrl scalar control points
  mutable usize last_hit{ 0 };
};

template<ieee754_floating F>
[[nodiscard]] inline bspline<F>
make_bspline_from_ctrl(raw_slice<const F> knots, raw_slice<const F> ctrl, u32 degree, build_info<F> *info = nullptr) noexcept
{
  bspline<F> s{};
  s.degree = degree;
  if ( degree == 0 || degree > bspline_max_degree ) {
    if ( info ) info->status = build_status::invalid_argument;
    return s;
  }
  if ( knots.size() != ctrl.size() + degree + 1 ) {
    if ( info ) info->status = build_status::size_mismatch;
    return s;
  }
  if ( ctrl.size() < degree + 1 ) {
    if ( info ) info->status = build_status::too_few_points;
    return s;
  }
  for ( usize i = 1; i < knots.size(); ++i )
    if ( knots[i] < knots[i - 1] ) {
      if ( info ) info->status = build_status::non_monotonic_x;
      return s;
    }

  s.knots.reserve(knots.size());
  s.ctrl.reserve(ctrl.size());
  for ( usize i = 0; i < knots.size(); ++i ) s.knots.emplace_back(knots[i]);
  for ( usize i = 0; i < ctrl.size(); ++i ) s.ctrl.emplace_back(ctrl[i]);

  if ( info ) info->status = build_status::ok;
  return s;
}

template<ieee754_floating F>
[[nodiscard]] inline vector<F>
make_uniform_clamped_knots(usize n_ctrl, u32 degree, F t_min, F t_max) noexcept
{
  vector<F> u;
  if ( degree == 0 || n_ctrl < degree + 1 ) return u;
  const usize m = n_ctrl + degree + 1;
  u.reserve(m);
  for ( u32 k = 0; k <= degree; ++k ) u.emplace_back(t_min);

  const usize n_int = n_ctrl - degree - 1;
  for ( usize i = 1; i <= n_int; ++i ) {
    const F t = t_min + (t_max - t_min) * F(i) / F(n_int + 1);
    u.emplace_back(t);
  }
  for ( u32 k = 0; k <= degree; ++k ) u.emplace_back(t_max);
  return u;
}

namespace __impl_bspline
{

template<bool Fixed, ieee754_floating F>
[[gnu::noinline]] inline void
bspline_basis_dynamic(const F *__restrict__ u, usize k, u32 p, F x, F *__restrict__ B) noexcept
{
  F left[bspline_max_degree + 1];
  F right[bspline_max_degree + 1];
  B[0] = F(1);
  for ( u32 j = 1; j <= p; ++j ) {
    left[j] = x - u[k + 1 - j];
    right[j] = u[k + j] - x;
    F saved = F(0);
    for ( u32 r = 0; r < j; ++r ) {
      const F denom = right[r + 1] + left[j - r];
      const F temp = denom > F(0) ? B[r] / denom : F(0);
      B[r] = Fixed ? math::fma<F>(right[r + 1], temp, saved) : saved + right[r + 1] * temp;
      saved = left[j - r] * temp;
    }
    B[j] = saved;
  }
}

template<u32 Degree, bool Prepared, ieee754_floating F>
[[gnu::always_inline]] inline void
basis_rows(const F *__restrict__ hi, F x, const F *__restrict__ inverse, F *__restrict__ B) noexcept
{
  if constexpr ( Degree ) {
    const F *lo = hi - Degree;
    F previous[Degree];
    basis_rows<Degree - 1, Prepared, F>(hi, x, inverse, previous);
    F saved = F(0);
    for ( u32 j = 0; j < Degree; ++j ) {
      const F left = x - lo[j];
      const F right = hi[j] - x;
      F temp;
      if constexpr ( Prepared )
        temp = previous[j] * inverse[Degree * (Degree - 1) / 2 + j];
      else
        temp = previous[j] / (right + left);
      B[j] = math::fma<F>(right, temp, saved);
      saved = left * temp;
    }
    B[Degree] = saved;
  } else
    B[0] = F(1);
}

template<u32 Degree, ieee754_floating F>
[[gnu::always_inline]] inline void
bspline_basis_fixed(const F *__restrict__ u, usize k, F x, F *__restrict__ B) noexcept
{
  // inside a positive span all left and right distances sum to a positive width
  if ( x >= u[k] && x <= u[k + 1] && u[k + 1] > u[k] )
    basis_rows<Degree, false, F>(u + k + 1, x, nullptr, B);
  else
    bspline_basis_dynamic<true, F>(u, k, Degree, x, B);
}

template<u32 Degree, ieee754_floating F>
[[gnu::always_inline]] inline void
bspline_basis_fixed_prepared(const F *__restrict__ u, usize k, F x, const F *__restrict__ inverse, F *__restrict__ B) noexcept
{
  basis_rows<Degree, true, F>(u + k + 1, x, inverse, B);
}

template<ieee754_floating F>
[[gnu::always_inline]] inline void
bspline_basis(const F *__restrict__ u, usize k, u32 p, F x, F *__restrict__ B) noexcept
{
  switch ( p ) {
  case 1:
    return bspline_basis_fixed<1, F>(u, k, x, B);
  case 2:
    return bspline_basis_fixed<2, F>(u, k, x, B);
  case 3:
    return bspline_basis_fixed<3, F>(u, k, x, B);
  case 4:
    return bspline_basis_fixed<4, F>(u, k, x, B);
  case 5:
    return bspline_basis_fixed<5, F>(u, k, x, B);
  default:
    return bspline_basis_dynamic<false, F>(u, k, p, x, B);
  }
}

template<ieee754_floating F>
[[gnu::always_inline]] inline void
bspline_basis_prepared(const F *__restrict__ u, usize k, u32 p, F x, const F *__restrict__ inverse, F *__restrict__ B) noexcept
{
  switch ( p ) {
  case 1:
    return bspline_basis_fixed_prepared<1, F>(u, k, x, inverse, B);
  case 2:
    return bspline_basis_fixed_prepared<2, F>(u, k, x, inverse, B);
  case 3:
    return bspline_basis_fixed_prepared<3, F>(u, k, x, inverse, B);
  case 4:
    return bspline_basis_fixed_prepared<4, F>(u, k, x, inverse, B);
  case 5:
    return bspline_basis_fixed_prepared<5, F>(u, k, x, inverse, B);
  default:
    break;
  }
  F left[bspline_max_degree + 1];
  F right[bspline_max_degree + 1];
  usize inverse_index = 0;
  B[0] = F(1);
  for ( u32 j = 1; j <= p; ++j ) {
    left[j] = x - u[k + 1 - j];
    right[j] = u[k + j] - x;
    F saved = F(0);
    for ( u32 r = 0; r < j; ++r ) {
      const F temp = B[r] * inverse[inverse_index++];
      B[r] = math::fma<F>(right[r + 1], temp, saved);
      saved = left[j - r] * temp;
    }
    B[j] = saved;
  }
}

[[nodiscard, gnu::always_inline]] inline constexpr usize
basis_inverse_width(u32 degree) noexcept
{
  return usize(degree) * usize(degree + 1) / 2;
}

template<ieee754_floating F>
inline void
prepare_basis_inverse(const F *__restrict__ knots, usize n_ctrl, u32 degree, vector<F> &out) noexcept
{
  out.set_size(0);
  if ( degree == 0 || n_ctrl <= degree ) return;
  const usize width = basis_inverse_width(degree);
  out = vector<F>((n_ctrl - degree) * width, F(0));
  out.set_size((n_ctrl - degree) * width);
  usize index = 0;
  for ( usize span = degree; span < n_ctrl; ++span )
    for ( u32 j = 1; j <= degree; ++j )
      for ( u32 r = 0; r < j; ++r ) {
        out[index++] = knots[span + r + 1] - knots[span + r + 1 - j];
      }
  __spline_arch::positive_reciprocal_in_place(out.data(), out.size());
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline const F *
basis_inverse_for(const vector<F> &inverse, usize span, u32 degree) noexcept
{
  return inverse.data() + (span - degree) * basis_inverse_width(degree);
}

template<ieee754_floating F>
[[gnu::always_inline]] inline void
bspline_basis_cached(const F *__restrict__ knots, usize n_ctrl, usize span, u32 degree, F x, const vector<F> &inverse,
                     F *__restrict__ basis) noexcept
{
  const usize expected = (n_ctrl - degree) * basis_inverse_width(degree);
  if ( inverse.size() == expected ) {
    bspline_basis_prepared<F>(knots, span, degree, x, basis_inverse_for<F>(inverse, span, degree), basis);
    return;
  }
  bspline_basis<F>(knots, span, degree, x, basis);
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline usize
bspline_span(const F *u, usize n_ctrl, u32 degree, F x, usize &last) noexcept
{
  if ( x >= u[n_ctrl] ) return last = n_ctrl - 1;
  if ( !(x > u[degree]) ) return last = degree;
  const usize count = n_ctrl - degree;
  if ( last - degree < count ) {
    if ( (x >= u[last]) == (x < u[last + 1]) ) return last;
    if ( last + 1 < n_ctrl && ((x >= u[last + 1]) == (x < u[last + 2])) ) return ++last;
  }
  return last = degree + __impl_splines_bits::search_intervals(u + degree, count, x);
}

template<ieee754_floating F>
[[nodiscard, gnu::noinline]] inline F
deboor_dynamic(const F *__restrict__ knots, const F *__restrict__ ctrl, usize span, u32 degree, F x) noexcept
{
  F d[bspline_max_degree + 1];
  for ( u32 j = 0; j <= degree; ++j ) d[j] = ctrl[span - degree + j];
  for ( u32 r = 1; r <= degree; ++r ) {
    for ( u32 j = degree; j >= r; --j ) {
      const F lo = knots[span + j - degree];
      const F denom = knots[span + 1 + j - r] - lo;
      const F alpha = denom > F(0) ? (x - lo) / denom : F(0);
      d[j] = math::fma<F>(alpha, d[j] - d[j - 1], d[j - 1]);
    }
  }
  return d[degree];
}

template<u32 Width, ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline F
deboor_row(const F *__restrict__ hi, const F *__restrict__ d, F x) noexcept
{
  const F *lo = hi - Width;
  F next[Width];
  for ( u32 j = 0; j < Width; ++j ) {
    const F alpha = (x - lo[j]) / (hi[j] - lo[j]);
    next[j] = math::fma<F>(alpha, d[j + 1] - d[j], d[j]);
  }
  if constexpr ( Width > 1 )
    return deboor_row<Width - 1, F>(hi, next, x);
  else
    return next[0];
}

template<u32 Degree, ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline F
deboor_fixed(const F *__restrict__ knots, const F *__restrict__ ctrl, usize span, F x) noexcept
{
  // every knot interval used below contains the selected span
  if ( !(knots[span + 1] > knots[span]) ) [[unlikely]]
    return deboor_dynamic<F>(knots, ctrl, span, Degree, x);

#if defined(__micron_optimizing) && !defined(__micron_simd_generic) && !defined(MICRON_NO_SIMD)                                            \
    && (defined(__micron_x86_fma) || (defined(__micron_arch_arm64) && defined(__micron_arm_neon)))
  if constexpr ( Degree == 3 && sizeof(F) == 8 ) {
    using V = simd::d128;
    const auto load = [](const F *p) {
      V pair;
      __builtin_memcpy(&pair, p, sizeof(pair));
      return pair;
    };
    const auto blend = [](V a, V b, V t) {
#if defined(__micron_x86_fma)
      return simd::fma::fma_f64(t, b - a, a);
#else
      return simd::neon::fma_f64(a, t, b - a);
#endif
    };
    const F *lo = knots + span - 2, *hi = knots + span + 1;
    const F *d = ctrl + span - 3;
    // pair the last blend of the first row with the final blend to issue all six ratios together
    const V q{ double(x), double(x) }, end{ double(hi[2]), double(hi[0]) };
    const V k0 = load(lo), k1 = load(lo + 1), k2{ double(lo[2]), double(lo[2]) };
    const V top = load(hi);
    const V a = (q - k0) / (top - k0);
    const V b = (q - k1) / (top - k1);
    const V c = (q - k2) / (end - k2);
    const V uv = blend(load(d), load(d + 1), a);
    const F w = math::fma<F>(c[0], d[3] - d[2], d[2]);
    const V pq = blend(uv, V{ uv[1], double(w) }, b);
    return math::fma<F>(c[1], pq[1] - pq[0], pq[0]);
  }
#endif
  return deboor_row<Degree, F>(knots + span + 1, ctrl + span - Degree, x);
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline F
evaluate(const bspline<F> &s, F x, usize &last) noexcept
{
  const usize n_ctrl = s.ctrl.size();
  const u32 p = s.degree;
  if ( n_ctrl == 0 || p == 0 ) return F(0);

  const F *__restrict__ u = s.knots.data();
  const F *__restrict__ P = s.ctrl.data();
  if ( x < u[p] ) x = u[p];
  if ( x > u[n_ctrl] ) x = u[n_ctrl];
  const usize k = bspline_span<F>(u, n_ctrl, p, x, last);

  switch ( p ) {
  case 1:
    return deboor_fixed<1, F>(u, P, k, x);
  case 2:
    return deboor_fixed<2, F>(u, P, k, x);
  case 3:
    return deboor_fixed<3, F>(u, P, k, x);
  case 4:
    return deboor_fixed<4, F>(u, P, k, x);
  case 5:
    return deboor_fixed<5, F>(u, P, k, x);
  default:
    return deboor_dynamic<F>(u, P, k, p, x);
  }
}

template<u32 Degree, ieee754_floating F>
inline void
deboor_run(const F *__restrict__ hi, const F *__restrict__ ctrl, F x, const F *__restrict__ xq, F *__restrict__ out, usize count) noexcept
{
  out[0] = deboor_row<Degree, F>(hi, ctrl, x);
  for ( usize j = 1; j < count; ++j ) out[j] = deboor_row<Degree, F>(hi, ctrl, xq[j]);
}

template<ieee754_floating F>
inline void
evaluate_many(const bspline<F> &s, const F *__restrict__ xq, F *__restrict__ out, usize count, usize &last) noexcept
{
  const usize n = s.ctrl.size();
  const u32 p = s.degree;
  if ( !n || !p ) {
    for ( usize i = 0; i < count; ++i ) out[i] = F(0);
    return;
  }
  const F *__restrict__ u = s.knots.data();
  const F *__restrict__ ctrl = s.ctrl.data();
  for ( usize i = 0; i < count; ) {
    F x = xq[i];
    if ( x < u[p] ) x = u[p];
    if ( x > u[n] ) x = u[n];
    const usize k = bspline_span<F>(u, n, p, x, last);
    if ( p > 5 || !(u[k + 1] > u[k]) ) {
      out[i++] = deboor_dynamic<F>(u, ctrl, k, p, x);
      continue;
    }
    // only strict interior queries share the span without another endpoint check
    const usize begin = i++;
    while ( i < count && xq[i] > u[k] && xq[i] < u[k + 1] ) ++i;
    const F *hi = u + k + 1;
    const F *points = ctrl + k - p;
    switch ( p ) {
    case 1:
      deboor_run<1, F>(hi, points, x, xq + begin, out + begin, i - begin);
      break;
    case 2:
      deboor_run<2, F>(hi, points, x, xq + begin, out + begin, i - begin);
      break;
    case 3:
      deboor_run<3, F>(hi, points, x, xq + begin, out + begin, i - begin);
      break;
    case 4:
      deboor_run<4, F>(hi, points, x, xq + begin, out + begin, i - begin);
      break;
    case 5:
      deboor_run<5, F>(hi, points, x, xq + begin, out + begin, i - begin);
      break;
    }
  }
}

};      // namespace __impl_bspline

template<ieee754_floating F>
[[nodiscard, gnu::flatten]] inline F
evaluate(const bspline<F> &s, F x) noexcept
{
  return __impl_bspline::evaluate<F>(s, x, s.last_hit);
}

template<ieee754_floating F>
[[nodiscard]] inline bspline<F>
derivative_spline(const bspline<F> &s) noexcept
{
  bspline<F> out{};
  if ( s.degree == 0 ) return out;
  const u32 p = s.degree;
  const usize n_ctrl = s.ctrl.size();
  if ( n_ctrl < 2 ) return out;
  out.degree = p - 1;
  out.knots.reserve(s.knots.size() - 2);
  for ( usize i = 1; i + 1 < s.knots.size(); ++i ) out.knots.emplace_back(s.knots[i]);
  out.ctrl.reserve(n_ctrl - 1);
  const F *u = s.knots.data();
  const F *P = s.ctrl.data();
  for ( usize i = 0; i + 1 < n_ctrl; ++i ) {
    const F denom = u[i + p + 1] - u[i + 1];
    F q = F(0);
    if ( denom > F(0) ) q = F(p) * (P[i + 1] - P[i]) / denom;
    out.ctrl.emplace_back(q);
  }
  return out;
}

template<ieee754_floating F>
[[nodiscard]] inline vector<F>
make_averaged_clamped_knots(const F *xs, usize n, u32 degree) noexcept
{
  vector<F> u;
  if ( degree == 0 || n < degree + 1 ) return u;
  const usize m = n + degree + 1;
  u.reserve(m);
  for ( u32 k = 0; k <= degree; ++k ) u.emplace_back(xs[0]);

  for ( usize i = 1; i + degree < n; ++i ) {
    F s = F(0);
    for ( u32 k = 0; k < degree; ++k ) s += xs[i + k];
    u.emplace_back(s / F(degree));
  }
  for ( u32 k = 0; k <= degree; ++k ) u.emplace_back(xs[n - 1]);
  return u;
}

template<ieee754_floating F>
[[nodiscard]] inline bspline<F>
make_bspline_interpolating(raw_slice<const F> xs, raw_slice<const F> ys, u32 degree, build_info<F> *info = nullptr) noexcept
{
  bspline<F> s{};
  s.degree = degree;
  if ( degree == 0 || degree > bspline_max_degree ) {
    if ( info ) info->status = build_status::invalid_argument;
    return s;
  }
  if ( xs.size() != ys.size() ) {
    if ( info ) info->status = build_status::size_mismatch;
    return s;
  }
  if ( xs.size() < degree + 1 ) {
    if ( info ) info->status = build_status::too_few_points;
    return s;
  }
  if ( !__impl_splines_bits::strictly_increasing<F>(xs.ptr, xs.size()) ) {
    if ( info ) info->status = build_status::non_monotonic_x;
    return s;
  }

  const usize n = xs.size();
  const u32 p = degree;
  const usize kl = p, ku = p;
  const usize nb = kl + ku + 1;

  s.knots = make_averaged_clamped_knots<F>(xs.ptr, n, p);
  if ( s.knots.size() != n + p + 1 ) {
    if ( info ) info->status = build_status::degenerate;
    return s;
  }
  const F *__restrict__ u = s.knots.data();

  vector<F> AB(nb * n, F(0));
  AB.set_size(nb * n);
  for ( usize i = 0; i < nb * n; ++i ) AB[i] = F(0);

  vector<F> rhs(n, F(0));
  rhs.set_size(n);

  usize last_hit = 0;
  F basis[bspline_max_degree + 1];
  for ( usize i = 0; i < n; ++i ) {
    const F xi = xs[i];
    const usize k = __impl_bspline::bspline_span<F>(u, n, p, xi, last_hit);
    __impl_bspline::bspline_basis<F>(u, k, p, xi, basis);
    for ( u32 j = 0; j <= p; ++j ) {
      const usize col = k - p + j;
      const usize band = (i + ku) - col;
      AB[band * n + col] = basis[j];
    }
    rhs[i] = ys[i];
  }

  if ( !linalg::gband_lu_solve<F>(AB.data(), kl, ku, n, rhs.data()) ) {
    if ( info ) info->status = build_status::singular_system;
    s.knots.set_size(0);
    return s;
  }

  s.ctrl.reserve(n);
  for ( usize i = 0; i < n; ++i ) s.ctrl.emplace_back(rhs[i]);
  if ( info ) info->status = build_status::ok;
  return s;
}

};      // namespace splines
};      // namespace math
};      // namespace micron
