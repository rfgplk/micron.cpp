//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// additive B-spline, NURBS, Bezier, closed, and packed curves

#include "../../slice.hpp"
#include "../../types.hpp"
#include "../../vector/vector.hpp"
#include "../ieee.hpp"
#include "../quants/vec.hpp"
#include "../sqrt.hpp"
#include "bits/kernels.hpp"
#include "bspline_helpers.hpp"
#include "curve_nd.hpp"
#include "piecewise_1d.hpp"
#include "policies.hpp"
#include "smoothing.hpp"

namespace micron
{
namespace math
{
namespace splines
{

template<ieee754_floating F, usize D>
  requires(D >= 2 && D <= 16)
struct bspline_curve_nd {
  u32 degree{ 0 };
  vector<F> knots;
  vector<vec<F, D>> ctrl;
  vector<F> __basis_inverse;
  mutable usize last_hit{ 0 };
  extension_mode mode{ extension_mode::clamp };
};

template<ieee754_floating F, usize D>
  requires(D >= 2 && D <= 16)
struct nurbs_curve_nd {
  u32 degree{ 0 };
  vector<F> knots;
  vector<vec<F, D>> ctrl;
  vector<F> weights;
  vector<F> __basis_inverse;
  mutable usize last_hit{ 0 };
  extension_mode mode{ extension_mode::clamp };
};

template<ieee754_floating F, usize D>
inline void
rebuild_basis_cache(bspline_curve_nd<F, D> &s) noexcept
{
  __impl_bspline::prepare_basis_inverse<F>(s.knots.data(), s.ctrl.size(), s.degree, s.__basis_inverse);
}

template<ieee754_floating F, usize D>
inline void
rebuild_basis_cache(nurbs_curve_nd<F, D> &s) noexcept
{
  __impl_bspline::prepare_basis_inverse<F>(s.knots.data(), s.ctrl.size(), s.degree, s.__basis_inverse);
}

template<ieee754_floating F, usize D>
inline void
invalidate_basis_cache(bspline_curve_nd<F, D> &s) noexcept
{
  s.__basis_inverse.set_size(0);
}

template<ieee754_floating F, usize D>
inline void
invalidate_basis_cache(nurbs_curve_nd<F, D> &s) noexcept
{
  s.__basis_inverse.set_size(0);
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline spline_domain<F>
domain(const bspline_curve_nd<F, D> &s) noexcept
{
  return s.ctrl.size() ? spline_domain<F>{ s.knots[s.degree], s.knots[s.ctrl.size()], true } : spline_domain<F>{};
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline spline_domain<F>
domain(const nurbs_curve_nd<F, D> &s) noexcept
{
  return s.ctrl.size() ? spline_domain<F>{ s.knots[s.degree], s.knots[s.ctrl.size()], true } : spline_domain<F>{};
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline bspline_curve_nd<F, D>
make_bspline_curve_from_ctrl(raw_slice<const F> knots, const vec<F, D> *ctrl, usize n_ctrl, u32 degree,
                             build_info<F> *info = nullptr) noexcept
{
  bspline_curve_nd<F, D> out{};
  out.degree = degree;
  if ( !ctrl || !__impl_bspline_helpers::valid_knots<F>(knots, n_ctrl, degree) ) {
    if ( info ) info->status = build_status::invalid_argument;
    return out;
  }
  __impl_curve_nd::copy_array(out.knots, knots.ptr, knots.size());
  __impl_curve_nd::copy_array(out.ctrl, ctrl, n_ctrl);
  rebuild_basis_cache(out);
  if ( info ) info->status = build_status::ok;
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline nurbs_curve_nd<F, D>
make_nurbs_curve(raw_slice<const F> knots, const vec<F, D> *ctrl, raw_slice<const F> weights, usize n_ctrl, u32 degree,
                 build_info<F> *info = nullptr) noexcept
{
  nurbs_curve_nd<F, D> out{};
  out.degree = degree;
  if ( !ctrl || weights.size() != n_ctrl || !__impl_bspline_helpers::valid_knots<F>(knots, n_ctrl, degree) ) {
    if ( info ) info->status = weights.size() != n_ctrl ? build_status::size_mismatch : build_status::invalid_argument;
    return out;
  }
  for ( usize i = 0; i < n_ctrl; ++i )
    if ( !(weights[i] > F(0)) ) {
      if ( info ) info->status = build_status::invalid_argument;
      return out;
    }
  __impl_curve_nd::copy_array(out.knots, knots.ptr, knots.size());
  __impl_curve_nd::copy_array(out.ctrl, ctrl, n_ctrl);
  __impl_curve_nd::copy_array(out.weights, weights.ptr, n_ctrl);
  rebuild_basis_cache(out);
  if ( info ) info->status = build_status::ok;
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline bspline_curve_nd<F, D>
make_closed_bspline_curve(const vec<F, D> *ctrl, usize n_ctrl, u32 degree, build_info<F> *info = nullptr) noexcept
{
  bspline_curve_nd<F, D> out{};
  if ( !ctrl || degree == 0 || degree > bspline_max_degree || n_ctrl < degree + 1 ) {
    if ( info ) info->status = build_status::invalid_argument;
    return out;
  }
  const usize extended = n_ctrl + degree;
  out.degree = degree;
  out.mode = extension_mode::periodic;
  out.knots = make_periodic_uniform_knots<F>(extended, degree, F(0), F(n_ctrl));
  out.ctrl.reserve(extended);
  for ( usize i = 0; i < n_ctrl; ++i ) out.ctrl.emplace_back(ctrl[i]);
  for ( usize i = 0; i < degree; ++i ) out.ctrl.emplace_back(ctrl[i]);
  rebuild_basis_cache(out);
  if ( info ) info->status = build_status::ok;
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline nurbs_curve_nd<F, D>
make_closed_nurbs_curve(const vec<F, D> *ctrl, raw_slice<const F> weights, usize n_ctrl, u32 degree, build_info<F> *info = nullptr) noexcept
{
  nurbs_curve_nd<F, D> out{};
  if ( !ctrl || weights.size() != n_ctrl || degree == 0 || degree > bspline_max_degree || n_ctrl < degree + 1 ) {
    if ( info ) info->status = weights.size() != n_ctrl ? build_status::size_mismatch : build_status::invalid_argument;
    return out;
  }
  for ( usize i = 0; i < n_ctrl; ++i )
    if ( !(weights[i] > F(0)) ) {
      if ( info ) info->status = build_status::invalid_argument;
      return out;
    }
  const usize extended = n_ctrl + degree;
  out.degree = degree;
  out.mode = extension_mode::periodic;
  out.knots = make_periodic_uniform_knots<F>(extended, degree, F(0), F(n_ctrl));
  out.ctrl.reserve(extended);
  out.weights.reserve(extended);
  for ( usize i = 0; i < extended; ++i ) {
    const usize source = i < n_ctrl ? i : i - n_ctrl;
    out.ctrl.emplace_back(ctrl[source]);
    out.weights.emplace_back(weights[source]);
  }
  rebuild_basis_cache(out);
  if ( info ) info->status = build_status::ok;
  return out;
}

namespace __impl_curve_extensions
{

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline F
map_parameter(F value, F lo, F hi, extension_mode mode) noexcept
{
  if ( mode == extension_mode::periodic ) return __impl_piecewise_1d::map_periodic<F>(value, lo, hi);
  if ( mode == extension_mode::reflect ) return __impl_piecewise_1d::map_reflect<F>(value, lo, hi);
  if ( mode == extension_mode::polynomial ) return value;
  if ( value < lo ) return lo;
  if ( value > hi ) return hi;
  return value;
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline bool
outside_domain(F value, F lo, F hi) noexcept
{
  return value < lo || value > hi;
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline F
reflection_derivative_sign(F value, F lo, F hi, u32 order) noexcept
{
  if ( (order & 1u) == 0 || (value >= lo && value <= hi) ) return F(1);
  const F width = hi - lo;
  if ( !(width > F(0)) ) return F(1);
  const F cell = math::mk::round_ns::floor<F>((value - lo) / width);
  const F half = math::mk::round_ns::floor<F>(cell * F(0.5));
  return cell - F(2) * half != F(0) ? F(-1) : F(1);
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline F
binomial(u32 n, u32 k) noexcept
{
  if ( k > n ) return F(0);
  if ( n <= bspline_max_degree ) {
    struct table {
      u16 row[bspline_max_degree + 1][bspline_max_degree + 1]{};

      consteval table()
      {
        for ( u32 i = 0; i <= bspline_max_degree; ++i ) {
          row[i][0] = row[i][i] = 1;
          for ( u32 j = 1; j < i; ++j ) row[i][j] = row[i - 1][j - 1] + row[i - 1][j];
        }
      }
    };

    static constexpr table coefficients;
    return F(coefficients.row[n][k]);
  }
  if ( k > n - k ) k = n - k;
  F value = F(1);
  for ( u32 i = 1; i <= k; ++i ) value = value * F(n - k + i) / F(i);
  return value;
}

template<ieee754_floating F, usize D, typename Curve>
[[nodiscard, gnu::always_inline]] inline vec<F, D>
project(const Curve &s, usize first, u32 degree, const F *basis, F &weight) noexcept
{
  const auto *points = s.ctrl.data() + first;
  vec<F, D> out{};
  F sum = F(0);
  for ( u32 j = 0; j <= degree; ++j ) {
    F coefficient = basis[j];
    if constexpr ( requires { s.weights; } ) {
      coefficient *= s.weights[first + j];
      sum += coefficient;
    }
    for ( usize d = 0; d < D; ++d ) out[d] = math::fma<F>(coefficient, points[j][d], out[d]);
  }
  weight = sum;
  return out;
}

template<ieee754_floating F, usize D, typename Curve>
[[nodiscard, gnu::always_inline]] inline vec<F, D>
curve_value(const Curve &s, F t, usize &last, u32 degree) noexcept
{
  const usize n_ctrl = s.ctrl.size();
  const usize span = __impl_bspline::bspline_span<F>(s.knots.data(), n_ctrl, degree, t, last);
  F local[bspline_max_degree + 1];
  __impl_bspline::bspline_basis_cached<F>(s.knots.data(), n_ctrl, span, degree, t, s.__basis_inverse, local);
  F weight;
  auto out = project<F, D>(s, span - degree, degree, local, weight);
  if constexpr ( requires { s.weights; } )
    if ( weight != F(0) ) out *= F(1) / weight;
  return out;
}

template<ieee754_floating F, usize D, typename Curve>
[[nodiscard, gnu::noinline]] inline vec<F, D>
curve_dynamic(const Curve &s, F t, usize &last) noexcept
{
  return curve_value<F, D>(s, t, last, s.degree);
}

template<ieee754_floating F, usize D>
[[nodiscard, gnu::flatten]] inline vec<F, D>
evaluate_value_unextended(const bspline_curve_nd<F, D> &s, F t, usize &last) noexcept
{
  if ( s.degree == 3 ) return curve_value<F, D>(s, t, last, 3);
  return curve_dynamic<F, D>(s, t, last);
}

template<ieee754_floating F, usize D>
[[nodiscard, gnu::flatten]] inline vec<F, D>
evaluate_value_unextended(const nurbs_curve_nd<F, D> &s, F t, usize &last) noexcept
{
  if ( s.degree == 3 ) return curve_value<F, D>(s, t, last, 3);
  return curve_dynamic<F, D>(s, t, last);
}

template<ieee754_floating F, usize D, typename Curve>
[[nodiscard, gnu::always_inline]] inline vec<F, D>
curve_first(const Curve &s, F t, usize span, u32 degree) noexcept
{
  F local[bspline_max_degree + 1], first[bspline_max_degree + 1];
  __impl_bspline_helpers::local_basis_first<F>(s.knots.data(), s.ctrl.size(), span, degree, t, s.__basis_inverse, local, first);
  F slope_weight;
  auto out = project<F, D>(s, span - degree, degree, first, slope_weight);
  if constexpr ( requires { s.weights; } ) {
    F weight;
    const auto value = project<F, D>(s, span - degree, degree, local, weight);
    if ( weight == F(0) ) return {};
    const F inverse = F(1) / weight;
    for ( usize d = 0; d < D; ++d ) out[d] = (out[d] - slope_weight * (value[d] * inverse)) * inverse;
  }
  return out;
}

template<ieee754_floating F, usize D, typename Curve>
[[nodiscard, gnu::noinline]] inline vec<F, D>
curve_derivative_rows(const Curve &s, F t, u32 order, usize span) noexcept
{
  F derivatives[bspline_max_degree + 1][bspline_max_degree + 1];
  if ( order == 0 )
    __impl_bspline::bspline_basis_cached<F>(s.knots.data(), s.ctrl.size(), span, s.degree, t, s.__basis_inverse, derivatives[0]);
  else
    __impl_bspline_helpers::local_basis_derivatives<F>(s.knots.data(), span, s.degree, t, order, derivatives);
  const usize first = span - s.degree;
  if constexpr ( requires { s.weights; } ) {
    // apply the quotient rule as each numerator row becomes available
    F weight[bspline_max_degree + 1];
    vec<F, D> result[bspline_max_degree + 1];
    result[0] = project<F, D>(s, first, s.degree, derivatives[0], weight[0]);
    if ( weight[0] == F(0) ) return {};
    const F inverse = F(1) / weight[0];
    result[0] *= inverse;
    for ( u32 k = 1; k <= order; ++k ) {
      auto row = project<F, D>(s, first, s.degree, derivatives[k], weight[k]);
      for ( u32 i = 1; i <= k; ++i ) {
        const F factor = binomial<F>(k, i) * weight[i];
        for ( usize d = 0; d < D; ++d ) row[d] -= factor * result[k - i][d];
      }
      result[k] = row * inverse;
    }
    return result[order];
  } else {
    F unused;
    return project<F, D>(s, first, s.degree, derivatives[order], unused);
  }
}

template<ieee754_floating F, usize D, typename Curve>
[[nodiscard, gnu::always_inline]] inline vec<F, D>
curve_order(const Curve &s, F t, u32 order, usize &last) noexcept
{
  const usize n_ctrl = s.ctrl.size();
  if ( n_ctrl == 0 || order > s.degree ) return {};
  const usize span = __impl_bspline::bspline_span<F>(s.knots.data(), n_ctrl, s.degree, t, last);
  if ( order != 1 ) return curve_derivative_rows<F, D>(s, t, order, span);
  if ( s.degree == 3 ) return curve_first<F, D>(s, t, span, 3);
  return curve_first<F, D>(s, t, span, s.degree);
}

template<ieee754_floating F, usize D>
[[nodiscard, gnu::flatten]] inline vec<F, D>
evaluate_unextended(const bspline_curve_nd<F, D> &s, F t, u32 order, usize &last) noexcept
{
  return curve_order<F, D>(s, t, order, last);
}

template<ieee754_floating F, usize D>
[[nodiscard, gnu::flatten]] inline vec<F, D>
evaluate_unextended(const nurbs_curve_nd<F, D> &s, F t, u32 order, usize &last) noexcept
{
  return curve_order<F, D>(s, t, order, last);
}

template<ieee754_floating F, usize D, typename Curve>
[[nodiscard, gnu::noinline]] inline vec<F, D>
curve_extended(const Curve &s, F t, usize &last, F lo, F hi) noexcept
{
  if ( s.mode == extension_mode::zero ) return {};
  if ( s.mode == extension_mode::linear ) {
    const F edge = t < lo ? lo : hi;
    auto out = evaluate_value_unextended(s, edge, last);
    const auto slope = evaluate_unextended(s, edge, 1, last);
    for ( usize d = 0; d < D; ++d ) out[d] = math::fma<F>(slope[d], t - edge, out[d]);
    return out;
  }
  return evaluate_value_unextended(s, map_parameter(t, lo, hi, s.mode), last);
}

template<ieee754_floating F, usize D, typename Curve>
[[nodiscard, gnu::always_inline]] inline vec<F, D>
curve_query(const Curve &s, F t, usize &last) noexcept
{
  const usize n_ctrl = s.ctrl.size();
  if ( n_ctrl == 0 || s.degree == 0 ) return {};
  const F lo = s.knots[s.degree], hi = s.knots[n_ctrl];
  if ( outside_domain(t, lo, hi) ) return curve_extended<F, D>(s, t, last, lo, hi);
  return evaluate_value_unextended(s, t, last);
}

template<ieee754_floating F, usize D, typename Curve>
[[nodiscard, gnu::always_inline]] inline vec<F, D>
curve_derivative(const Curve &s, F t, u32 order) noexcept
{
  if ( order == 0 ) return evaluate<F, D>(s, t);
  const usize n_ctrl = s.ctrl.size();
  if ( n_ctrl == 0 || order > s.degree ) return {};
  const F lo = s.knots[s.degree], hi = s.knots[n_ctrl];
  F sign = F(1);
  if ( outside_domain(t, lo, hi) ) {
    if ( s.mode == extension_mode::zero || s.mode == extension_mode::clamp ) return {};
    if ( s.mode == extension_mode::linear && order != 1 ) return {};
    if ( s.mode == extension_mode::reflect ) sign = reflection_derivative_sign(t, lo, hi, order);
    t = map_parameter(t, lo, hi, s.mode);
  }
  auto out = evaluate_unextended(s, t, order, s.last_hit);
  if ( sign != F(1) )
    for ( usize d = 0; d < D; ++d ) out[d] = -out[d];
  return out;
}

template<ieee754_floating F>
[[nodiscard]] inline bool
factor_gband(F *__restrict__ matrix, usize lower, usize upper, usize n) noexcept
{
  auto at = [&](usize band, usize column) -> F & { return matrix[band * n + column]; };
  for ( usize pivot = 0; pivot < n; ++pivot ) {
    const F diagonal = at(upper, pivot);
    if ( diagonal == F(0) ) return false;
    const F inverse = F(1) / diagonal;
    // keep the inverse diagonal for back substitution
    at(upper, pivot) = inverse;
    const usize row_end = pivot + lower < n - 1 ? pivot + lower : n - 1;
    const usize column_end = pivot + upper < n - 1 ? pivot + upper : n - 1;
    for ( usize row = pivot + 1; row <= row_end; ++row ) {
      const usize lower_band = row + upper - pivot;
      const F multiplier = at(lower_band, pivot) * inverse;
      at(lower_band, pivot) = multiplier;
      for ( usize column = pivot + 1; column <= column_end; ++column ) {
        at(row + upper - column, column) -= multiplier * at(pivot + upper - column, column);
      }
    }
  }
  return true;
}

template<ieee754_floating F, usize D>
inline void
solve_gband_factored(const F *__restrict__ matrix, usize lower, usize upper, usize n, vec<F, D> *__restrict__ rhs) noexcept
{
  auto at = [&](usize band, usize column) -> const F & { return matrix[band * n + column]; };
  for ( usize row = 0; row < n; ++row ) {
    const usize begin = row > lower ? row - lower : 0;
    auto value = rhs[row];
    for ( usize column = begin; column < row; ++column ) {
      const F multiplier = at(row + upper - column, column);
      for ( usize d = 0; d < D; ++d ) value[d] = math::fma<F>(-multiplier, rhs[column][d], value[d]);
    }
    rhs[row] = value;
  }
  for ( usize row = n; row-- > 0; ) {
    const usize end = row + upper < n - 1 ? row + upper : n - 1;
    auto value = rhs[row];
    for ( usize column = row + 1; column <= end; ++column ) {
      const F multiplier = at(row + upper - column, column);
      for ( usize d = 0; d < D; ++d ) value[d] = math::fma<F>(-multiplier, rhs[column][d], value[d]);
    }
    rhs[row] = value * at(upper, row);
  }
}

// curve builders have already validated the sample order
template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline usize
fitting_span(const F *knots, usize n_ctrl, u32 degree, F x, usize &last) noexcept
{
  if ( x > knots[degree] )
    while ( last + 1 < n_ctrl && x >= knots[last + 1] ) ++last;
  return last;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline bool
lsq_curve_qr(raw_slice<const F> xs, const vec<F, D> *points, raw_slice<const F> weights, raw_slice<const F> knots, usize n_ctrl, u32 degree,
             vec<F, D> *solution) noexcept
{
  const usize width = usize(degree + 1);
  vector<F> upper(n_ctrl * width, F(0));
  upper.set_size(n_ctrl * width);
  for ( usize i = 0; i < n_ctrl; ++i ) solution[i] = {};
  usize last = degree;
  for ( usize sample = 0; sample < xs.size(); ++sample ) {
    const usize span = fitting_span(knots.ptr, n_ctrl, degree, xs[sample], last);
    const usize first = span - degree;
    F row[bspline_max_degree + 1];
    __impl_bspline::bspline_basis<F>(knots.ptr, span, degree, xs[sample], row);
    const F scale = weights.size() ? F(math::fsqrt(weights[sample])) : F(1);
    if ( weights.size() )
      for ( u32 j = 0; j <= degree; ++j ) row[j] *= scale;
    vec<F, D> rhs{};
    for ( usize d = 0; d < D; ++d ) rhs[d] = scale * points[sample][d];
    for ( usize column = first; column <= span; ++column ) {
      const usize local = column - first;
      F *diagonal = upper.data() + column * width;
      const F a = diagonal[0];
      const F b = row[local];
      if ( b == F(0) ) continue;
      const F radius = F(math::fsqrt(a * a + b * b));
      if ( !(radius > F(0)) ) continue;
      const F inverse_radius = F(1) / radius;
      const F cosine = a * inverse_radius;
      const F sine = b * inverse_radius;
      diagonal[0] = math::fma<F>(sine, b, cosine * a);
      for ( usize j = 1; j <= span - column; ++j ) {
        const F old_upper = diagonal[j];
        const F old_row = row[local + j];
        diagonal[j] = math::fma<F>(sine, old_row, cosine * old_upper);
        row[local + j] = math::fma<F>(cosine, old_row, -sine * old_upper);
      }
      for ( usize d = 0; d < D; ++d ) {
        const F old_transformed = solution[column][d];
        solution[column][d] = math::fma<F>(sine, rhs[d], cosine * old_transformed);
        rhs[d] = math::fma<F>(cosine, rhs[d], -sine * old_transformed);
      }
    }
  }
  const F tiny = sizeof(F) <= 4 ? F(1e-12) : F(1e-28);
  for ( usize row = n_ctrl; row-- > 0; ) {
    auto value = solution[row];
    const usize end = row + degree < n_ctrl - 1 ? row + degree : n_ctrl - 1;
    for ( usize column = row + 1; column <= end; ++column ) {
      const F multiplier = upper[row * width + column - row];
      for ( usize d = 0; d < D; ++d ) value[d] = math::fma<F>(-multiplier, solution[column][d], value[d]);
    }
    const F diagonal = upper[row * width];
    if ( !(math::fabs(diagonal) > tiny) ) return false;
    solution[row] = value * (F(1) / diagonal);
  }
  return true;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline bool
lsq_curve_normal(raw_slice<const F> xs, const vec<F, D> *points, raw_slice<const F> weights, raw_slice<const F> knots, usize n_ctrl,
                 u32 degree, vec<F, D> *solution) noexcept
{
  const usize width = usize(degree + 1);
  vector<F> lower(n_ctrl * width, F(0));
  lower.set_size(n_ctrl * width);
  for ( usize i = 0; i < n_ctrl; ++i ) solution[i] = {};
  usize last = degree;
  for ( usize sample = 0; sample < xs.size(); ++sample ) {
    const usize span = fitting_span(knots.ptr, n_ctrl, degree, xs[sample], last);
    const usize first = span - degree;
    F row[bspline_max_degree + 1];
    __impl_bspline::bspline_basis<F>(knots.ptr, span, degree, xs[sample], row);
    const F weight = weights.size() ? weights[sample] : F(1);
    for ( u32 j = 0; j <= degree; ++j ) {
      const usize column = first + j;
      const F projected = weight * row[j];
      for ( usize d = 0; d < D; ++d ) solution[column][d] = math::fma<F>(projected, points[sample][d], solution[column][d]);
      for ( u32 k = 0; k <= j; ++k ) {
        const usize other = first + k;
        lower[column * width + column - other] = math::fma<F>(projected, row[k], lower[column * width + column - other]);
      }
    }
  }
  for ( usize row = 0; row < n_ctrl; ++row ) {
    const usize begin = row > degree ? row - degree : 0;
    for ( usize column = begin; column <= row; ++column ) {
      F value = lower[row * width + row - column];
      for ( usize k = begin; k < column; ++k ) value -= lower[row * width + row - k] * lower[column * width + column - k];
      if ( row == column ) {
        if ( !(value > F(0)) ) return false;
        lower[row * width] = F(math::fsqrt(value));
      } else {
        lower[row * width + row - column] = value / lower[column * width];
      }
    }
  }
  for ( usize row = 0; row < n_ctrl; ++row ) {
    const usize begin = row > degree ? row - degree : 0;
    auto value = solution[row];
    for ( usize column = begin; column < row; ++column ) {
      const F multiplier = lower[row * width + row - column];
      for ( usize d = 0; d < D; ++d ) value[d] = math::fma<F>(-multiplier, solution[column][d], value[d]);
    }
    lower[row * width] = F(1) / lower[row * width];
    solution[row] = value * lower[row * width];
  }
  for ( usize row = n_ctrl; row-- > 0; ) {
    const usize end = row + degree < n_ctrl - 1 ? row + degree : n_ctrl - 1;
    auto value = solution[row];
    for ( usize column = row + 1; column <= end; ++column ) {
      const F multiplier = lower[column * width + column - row];
      for ( usize d = 0; d < D; ++d ) value[d] = math::fma<F>(-multiplier, solution[column][d], value[d]);
    }
    solution[row] = value * lower[row * width];
  }
  return true;
}

};      // namespace __impl_curve_extensions

template<ieee754_floating F, usize D>
[[nodiscard, gnu::flatten]] inline vec<F, D>
evaluate(const bspline_curve_nd<F, D> &s, F t) noexcept
{
  return __impl_curve_extensions::curve_query<F, D>(s, t, s.last_hit);
}

template<ieee754_floating F, usize D>
[[nodiscard, gnu::flatten]] inline vec<F, D>
evaluate(const nurbs_curve_nd<F, D> &s, F t) noexcept
{
  return __impl_curve_extensions::curve_query<F, D>(s, t, s.last_hit);
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline vec<F, D>
evaluate(const bspline_curve_nd<F, D> &s, F t, spline_cursor &cursor) noexcept
{
  return __impl_curve_extensions::curve_query<F, D>(s, t, cursor.segment);
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline vec<F, D>
evaluate(const nurbs_curve_nd<F, D> &s, F t, spline_cursor &cursor) noexcept
{
  return __impl_curve_extensions::curve_query<F, D>(s, t, cursor.segment);
}

template<ieee754_floating F, usize D>
inline void
evaluate(const bspline_curve_nd<F, D> &s, const F *__restrict__ tq, vec<F, D> *__restrict__ out, usize n) noexcept
{
  for ( usize i = 0; i < n; ++i ) out[i] = evaluate<F, D>(s, tq[i]);
}

template<ieee754_floating F, usize D>
inline void
evaluate(const nurbs_curve_nd<F, D> &s, const F *__restrict__ tq, vec<F, D> *__restrict__ out, usize n) noexcept
{
  for ( usize i = 0; i < n; ++i ) out[i] = evaluate<F, D>(s, tq[i]);
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline bspline_curve_nd<F, D>
derivative_spline(const bspline_curve_nd<F, D> &s) noexcept
{
  bspline_curve_nd<F, D> out{};
  if ( s.degree == 0 || s.ctrl.size() < 2 ) return out;
  const u32 p = s.degree;
  out.degree = p - 1;
  out.mode = s.mode;
  out.knots.reserve(s.knots.size() - 2);
  for ( usize i = 1; i + 1 < s.knots.size(); ++i ) out.knots.emplace_back(s.knots[i]);
  out.ctrl.reserve(s.ctrl.size() - 1);
  for ( usize i = 0; i + 1 < s.ctrl.size(); ++i ) {
    vec<F, D> point{};
    const F denom = s.knots[i + p + 1] - s.knots[i + 1];
    if ( denom > F(0) )
      for ( usize d = 0; d < D; ++d ) point[d] = F(p) * (s.ctrl[i + 1][d] - s.ctrl[i][d]) / denom;
    out.ctrl.emplace_back(point);
  }
  rebuild_basis_cache(out);
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline vec<F, D>
derivative(const bspline_curve_nd<F, D> &s, F t, u32 order = 1) noexcept
{
  return __impl_curve_extensions::curve_derivative<F, D>(s, t, order);
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline vec<F, D>
derivative(const nurbs_curve_nd<F, D> &s, F t, u32 order = 1) noexcept
{
  return __impl_curve_extensions::curve_derivative<F, D>(s, t, order);
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline bspline_curve_nd<F, D>
make_bspline_curve_interpolating(raw_slice<const F> ts, const vec<F, D> *points, usize n, u32 degree,
                                 build_info<F> *info = nullptr) noexcept
{
  bspline_curve_nd<F, D> out{};
  out.degree = degree;
  if ( degree == 0 || degree > bspline_max_degree ) {
    if ( info ) info->status = build_status::invalid_argument;
    return out;
  }
  if ( !points || ts.size() != n ) {
    if ( info ) info->status = build_status::size_mismatch;
    return out;
  }
  if ( n < degree + 1 ) {
    if ( info ) info->status = build_status::too_few_points;
    return out;
  }
  if ( !__impl_splines_bits::strictly_increasing<F>(ts.ptr, n) ) {
    if ( info ) info->status = build_status::non_monotonic_x;
    return out;
  }
  out.knots = make_averaged_clamped_knots<F>(ts.ptr, n, degree);
  if ( out.knots.size() != n + degree + 1 ) {
    if ( info ) info->status = build_status::degenerate;
    return out;
  }
  const usize width = usize(2 * degree + 1);
  vector<F> matrix(width * n, F(0));
  matrix.set_size(width * n);
  usize last = degree;
  F local[bspline_max_degree + 1];
  for ( usize row = 0; row < n; ++row ) {
    const usize span = __impl_curve_extensions::fitting_span(out.knots.data(), n, degree, ts[row], last);
    __impl_bspline::bspline_basis<F>(out.knots.data(), span, degree, ts[row], local);
    for ( u32 j = 0; j <= degree; ++j ) {
      const usize column = span - degree + j;
      matrix[(row + degree - column) * n + column] = local[j];
    }
  }
  if ( !__impl_curve_extensions::factor_gband<F>(matrix.data(), degree, degree, n) ) {
    if ( info ) info->status = build_status::singular_system;
    out.knots.set_size(0);
    return out;
  }
  __impl_curve_nd::copy_array(out.ctrl, points, n);
  __impl_curve_extensions::solve_gband_factored<F, D>(matrix.data(), degree, degree, n, out.ctrl.data());
  rebuild_basis_cache(out);
  if ( info ) info->status = build_status::ok;
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline bspline_curve_nd<F, D>
make_lsq_bspline_curve(raw_slice<const F> ts, const vec<F, D> *points, usize n, raw_slice<const F> knots, u32 degree,
                       raw_slice<const F> weights = {}, lsq_method method = lsq_method::householder_qr,
                       build_info<F> *info = nullptr) noexcept
{
  bspline_curve_nd<F, D> out{};
  if ( !points || ts.size() != n ) {
    if ( info ) info->status = build_status::size_mismatch;
    return out;
  }
  const usize n_ctrl = knots.size() > degree + 1 ? knots.size() - degree - 1 : 0;
  if ( weights.size() != 0 && weights.size() != n ) {
    if ( info ) info->status = build_status::size_mismatch;
    return out;
  }
  if ( n < n_ctrl || !__impl_bspline_helpers::valid_knots<F>(knots, n_ctrl, degree) ) {
    if ( info ) info->status = build_status::invalid_argument;
    return out;
  }
  if ( !__impl_splines_bits::strictly_increasing<F>(ts.ptr, n) ) {
    if ( info ) info->status = build_status::non_monotonic_x;
    return out;
  }
  for ( usize i = 0; i < n; ++i ) {
    if ( ts[i] < knots[degree] || ts[i] > knots[n_ctrl] || (weights.size() && !(weights[i] > F(0))) ) {
      if ( info ) info->status = build_status::invalid_argument;
      return {};
    }
  }
  out.degree = degree;
  __impl_curve_nd::copy_array(out.knots, knots.ptr, knots.size());
  out.ctrl.reserve(n_ctrl);
  out.ctrl.set_size(n_ctrl);
  const bool solved = method == lsq_method::householder_qr
                          ? __impl_curve_extensions::lsq_curve_qr<F, D>(ts, points, weights, knots, n_ctrl, degree, out.ctrl.data())
                          : __impl_curve_extensions::lsq_curve_normal<F, D>(ts, points, weights, knots, n_ctrl, degree, out.ctrl.data());
  if ( !solved ) {
    if ( info ) info->status = build_status::singular_system;
    return {};
  }
  rebuild_basis_cache(out);
  if ( info ) info->status = build_status::ok;
  return out;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// Bezier curves

template<ieee754_floating F, usize D> struct bezier_curve_nd {
  vector<vec<F, D>> ctrl;
  extension_mode mode{ extension_mode::clamp };
};

template<ieee754_floating F, usize D> struct rational_bezier_curve_nd {
  vector<vec<F, D>> ctrl;
  vector<F> weights;
  extension_mode mode{ extension_mode::clamp };
};

template<ieee754_floating F, usize D>
[[nodiscard]] inline bezier_curve_nd<F, D>
make_bezier_curve(const vec<F, D> *ctrl, usize n_ctrl, build_info<F> *info = nullptr) noexcept
{
  bezier_curve_nd<F, D> out{};
  if ( !ctrl || n_ctrl < 2 || n_ctrl > bspline_max_degree + 1 ) {
    if ( info ) info->status = n_ctrl < 2 ? build_status::too_few_points : build_status::invalid_argument;
    return out;
  }
  __impl_curve_nd::copy_array(out.ctrl, ctrl, n_ctrl);
  if ( info ) info->status = build_status::ok;
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline rational_bezier_curve_nd<F, D>
make_rational_bezier_curve(const vec<F, D> *ctrl, raw_slice<const F> weights, usize n_ctrl, build_info<F> *info = nullptr) noexcept
{
  rational_bezier_curve_nd<F, D> out{};
  if ( !ctrl || n_ctrl < 2 || n_ctrl > bspline_max_degree + 1 || weights.size() != n_ctrl ) {
    if ( info ) info->status = weights.size() != n_ctrl ? build_status::size_mismatch : build_status::invalid_argument;
    return out;
  }
  for ( usize i = 0; i < n_ctrl; ++i ) {
    if ( !(weights[i] > F(0)) ) {
      if ( info ) info->status = build_status::invalid_argument;
      return {};
    }
  }
  __impl_curve_nd::copy_array(out.ctrl, ctrl, n_ctrl);
  __impl_curve_nd::copy_array(out.weights, weights.ptr, n_ctrl);
  if ( info ) info->status = build_status::ok;
  return out;
}

namespace __impl_curve_extensions
{

template<typename P>
[[nodiscard, gnu::always_inline]] inline P
mix(P a, P b, P t) noexcept
{
  if constexpr ( micron::is_floating_point_v<P> ) {
    return math::fma<P>(t, b - a, a);
  } else {
#if defined(__micron_optimizing) && !defined(__micron_simd_generic) && !defined(MICRON_NO_SIMD)
#if defined(__micron_x86_fma)
    return __spline_arch::__madd(t, b - a, a);
#elif defined(__micron_arm_neon)
#if defined(__micron_arch_arm64)
    if constexpr ( sizeof(a[0]) == 8 )
      return simd::neon::fma_f64(a, t, b - a);
    else
#endif
      return simd::neon::fma_f32(a, t, b - a);
#endif
#endif
  }
}

// use a fixed tail so the compiler can schedule independent blends together
template<usize N, typename P>
[[nodiscard, gnu::always_inline]] inline P
casteljau_tail(P t, P *row, usize count) noexcept
{
  if ( count >= N )
    for ( usize i = 0; i + 1 < N; ++i ) row[i] = mix(row[i], row[i + 1], t);
  if constexpr ( N > 2 ) return casteljau_tail<N - 1>(t, row, count);
  return row[0];
}

template<typename P, typename Input>
[[nodiscard, gnu::always_inline]] inline P
casteljau(P t, usize n, Input input) noexcept
{
  if ( n <= 4 ) {
    const P a = input(0);
    if ( n == 1 ) return a;
    const P b = input(1);
    const P ab = mix(a, b, t);
    if ( n == 2 ) return ab;
    const P c = input(2);
    const P bc = mix(b, c, t);
    const P abc = mix(ab, bc, t);
    if ( n == 3 ) return abc;
    const P cd = mix(c, input(3), t);
    return mix(abc, mix(bc, cd, t), t);
  }
  P row[bspline_max_degree + 1];
  for ( usize i = 0; i < n; ++i ) row[i] = input(i);
  while ( n > 8 ) {
    --n;
    for ( usize i = 0; i < n; ++i ) row[i] = mix(row[i], row[i + 1], t);
  }
  return casteljau_tail<8>(t, row, n);
}

template<bool Weighted, ieee754_floating F, usize D, typename P>
[[nodiscard, gnu::always_inline]] inline vec<F, D>
bezier_packet(const vec<F, D> *points, const F *weights, usize n, F t, P parameter) noexcept
{
  using lane = decltype(+parameter[0]);
  constexpr usize width = sizeof(P) / sizeof(F);
  constexpr usize tail = D % width;
  vec<F, D> out{};
  F weight{};
  for ( usize axis = 0; axis + width <= D; axis += width ) {
    const P result = casteljau(parameter, n, [&](usize i) {
      P value;
      __builtin_memcpy(&value, points[i].data + axis, sizeof(P));
      if constexpr ( Weighted ) value *= lane(weights[i]);
      return value;
    });
    __builtin_memcpy(out.data + axis, &result, sizeof(P));
  }
  if constexpr ( tail ) {
    // carry the homogeneous weight in the spare lane without reading vector padding
    const P result = casteljau(parameter, n, [&](usize i) {
      P value = P{} + lane(1);
      for ( usize j = 0; j < tail; ++j ) value[j] = lane(points[i][D - tail + j]);
      if constexpr ( Weighted ) value *= lane(weights[i]);
      return value;
    });
    for ( usize j = 0; j < tail; ++j ) out[D - tail + j] = F(result[j]);
    if constexpr ( Weighted ) weight = F(result[tail]);
  } else if constexpr ( Weighted ) {
    weight = casteljau(t, n, [&](usize i) { return weights[i]; });
  }
  if constexpr ( Weighted )
    if ( weight != F(0) ) out *= F(1) / weight;
  return out;
}

template<bool Weighted, ieee754_floating F, usize D>
[[nodiscard, gnu::always_inline]] inline vec<F, D>
bezier_point(const vec<F, D> *points, const F *weights, usize n, F t) noexcept
{
  if ( !n ) return {};
#if defined(__micron_optimizing) && !defined(__micron_simd_generic) && !defined(MICRON_NO_SIMD)
#if defined(__micron_x86_fma)
#if defined(__micron_x86_avx2)
  if constexpr ( sizeof(F) == 8 && D + Weighted > 2 )
    return bezier_packet<Weighted>(points, weights, n, t, simd::avx::splat_f64(double(t)));
  if constexpr ( sizeof(F) == 4 && D + Weighted > 4 ) return bezier_packet<Weighted>(points, weights, n, t, simd::avx::splat_f32(float(t)));
#endif
  if constexpr ( sizeof(F) == 8 ) return bezier_packet<Weighted>(points, weights, n, t, simd::sse::splat_f64(double(t)));
  if constexpr ( sizeof(F) == 4 ) return bezier_packet<Weighted>(points, weights, n, t, simd::sse::splat_f32(float(t)));
#elif defined(__micron_arm_neon)
#if defined(__micron_arch_arm64)
  if constexpr ( sizeof(F) == 8 ) return bezier_packet<Weighted>(points, weights, n, t, simd::neon::splat_f64(double(t)));
#endif
  if constexpr ( sizeof(F) == 4 ) return bezier_packet<Weighted>(points, weights, n, t, simd::neon::splat_f32(float(t)));
#endif
#endif
  vec<F, D> out{};
  for ( usize axis = 0; axis < D; ++axis ) {
    out[axis] = casteljau(t, n, [&](usize i) {
      if constexpr ( Weighted ) return points[i][axis] * weights[i];
      return points[i][axis];
    });
  }
  if constexpr ( Weighted ) {
    const F weight = casteljau(t, n, [&](usize i) { return weights[i]; });
    if ( weight != F(0) ) out *= F(1) / weight;
  }
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard, gnu::always_inline]] inline vec<F, D>
evaluate_bezier_unextended(const bezier_curve_nd<F, D> &s, F t) noexcept
{
  return bezier_point<false, F, D>(s.ctrl.data(), nullptr, s.ctrl.size(), t);
}

template<ieee754_floating F, usize D>
[[nodiscard, gnu::always_inline]] inline vec<F, D>
evaluate_bezier_unextended(const rational_bezier_curve_nd<F, D> &s, F t) noexcept
{
  return bezier_point<true, F, D>(s.ctrl.data(), s.weights.data(), s.ctrl.size(), t);
}

template<ieee754_floating F, usize D>
[[nodiscard, gnu::noinline]] vec<F, D>
evaluate_bezier_extended(const bezier_curve_nd<F, D> &s, F t) noexcept
{
  const usize n = s.ctrl.size();
  if ( s.mode == extension_mode::zero ) return {};
  if ( s.mode == extension_mode::linear ) {
    const usize edge = t < F(0) ? 0 : n - 1;
    vec<F, D> out = s.ctrl[edge];
    if ( n > 1 ) {
      const usize neighbor = edge == 0 ? 1 : edge - 1;
      const F direction = edge == 0 ? F(1) : F(-1);
      const F delta = t - (edge == 0 ? F(0) : F(1));
      for ( usize d = 0; d < D; ++d ) out[d] = math::fma<F>(F(n - 1) * direction * (s.ctrl[neighbor][d] - s.ctrl[edge][d]), delta, out[d]);
    }
    return out;
  }
  return evaluate_bezier_unextended<F, D>(s, map_parameter<F>(t, F(0), F(1), s.mode));
}

template<ieee754_floating F, usize D>
[[nodiscard, gnu::noinline]] vec<F, D>
evaluate_bezier_extended(const rational_bezier_curve_nd<F, D> &s, F t) noexcept
{
  const usize n = s.ctrl.size();
  if ( s.mode == extension_mode::zero ) return {};
  if ( s.mode == extension_mode::linear ) {
    const usize edge = t < F(0) ? 0 : n - 1;
    vec<F, D> out = s.ctrl[edge];
    if ( n > 1 && s.weights[edge] != F(0) ) {
      const usize neighbor = edge == 0 ? 1 : edge - 1;
      const F direction = edge == 0 ? F(1) : F(-1);
      const F scale = F(n - 1) * direction * s.weights[neighbor] / s.weights[edge];
      const F delta = t - (edge == 0 ? F(0) : F(1));
      for ( usize d = 0; d < D; ++d ) out[d] = math::fma<F>(scale * (s.ctrl[neighbor][d] - s.ctrl[edge][d]), delta, out[d]);
    }
    return out;
  }
  return evaluate_bezier_unextended<F, D>(s, map_parameter<F>(t, F(0), F(1), s.mode));
}

};      // namespace __impl_curve_extensions

template<ieee754_floating F, usize D>
[[nodiscard]] inline vec<F, D>
evaluate(const bezier_curve_nd<F, D> &s, F t) noexcept
{
  const usize n = s.ctrl.size();
  if ( n == 0 ) return {};
  if ( t >= F(0) && t <= F(1) ) return __impl_curve_extensions::evaluate_bezier_unextended<F, D>(s, t);
  return __impl_curve_extensions::evaluate_bezier_extended<F, D>(s, t);
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline vec<F, D>
evaluate(const rational_bezier_curve_nd<F, D> &s, F t) noexcept
{
  const usize n = s.ctrl.size();
  if ( n == 0 ) return {};
  if ( t >= F(0) && t <= F(1) ) return __impl_curve_extensions::evaluate_bezier_unextended<F, D>(s, t);
  return __impl_curve_extensions::evaluate_bezier_extended<F, D>(s, t);
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// closed and packed cubic curves

template<ieee754_floating F, usize D> struct closed_cubic_curve_nd {
  cubic_curve_nd<F, D> curve;
  F period{ F(0) };
};

template<ieee754_floating F, usize D>
[[nodiscard]] inline spline_domain<F>
domain(const closed_cubic_curve_nd<F, D> &s) noexcept
{
  return s.curve.ts.size() ? spline_domain<F>{ s.curve.ts[0], s.curve.ts[s.curve.ts.size() - 1], true } : spline_domain<F>{};
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline closed_cubic_curve_nd<F, D>
make_closed_cubic_curve(raw_slice<const F> ts, const vec<F, D> *points, usize n, build_info<F> *info = nullptr) noexcept
{
  closed_cubic_curve_nd<F, D> out{};
  if ( !points || ts.size() != n || n < 4 || !__impl_splines_bits::strictly_increasing<F>(ts.ptr, n) ) {
    if ( info ) info->status = ts.size() != n ? build_status::size_mismatch : build_status::invalid_argument;
    return out;
  }
  __impl_curve_nd::copy_array(out.curve.ts, ts.ptr, n);
  out.curve.seg.reserve(n - 1);
  out.curve.seg.set_size(n - 1);
  for ( usize d = 0; d < D; ++d ) {
    const F scale = F(1) + __impl_piecewise_1d::abs_value<F>(points[0][d]) + __impl_piecewise_1d::abs_value<F>(points[n - 1][d]);
    const F tolerance = (sizeof(F) <= 4 ? F(1e-5) : F(1e-12)) * scale;
    if ( __impl_piecewise_1d::abs_value<F>(points[0][d] - points[n - 1][d]) > tolerance ) {
      if ( info ) info->status = build_status::degenerate;
      return {};
    }
  }

  const usize m = n - 1;
  vector<F> lower(m - 1, F(0)), diagonal(m, F(0)), upper(m - 1, F(0));
  lower.set_size(m - 1);
  diagonal.set_size(m);
  upper.set_size(m - 1);
  vector<vec<F, D>> rhs(m, vec<F, D>{});
  rhs.set_size(m);
  const F alpha = ts[n - 1] - ts[n - 2];
  vec<F, D> previous{};
  for ( usize d = 0; d < D; ++d ) previous[d] = (points[n - 1][d] - points[n - 2][d]) / alpha;
  for ( usize i = 0; i < m; ++i ) {
    const F hp = i == 0 ? alpha : ts[i] - ts[i - 1];
    const F hn = ts[i + 1] - ts[i];
    diagonal[i] = F(2) * (hp + hn);
    if ( i > 0 ) lower[i - 1] = hp;
    if ( i + 1 < m ) upper[i] = hn;
    for ( usize d = 0; d < D; ++d ) {
      const F next = (points[i + 1][d] - points[i][d]) / hn;
      rhs[i][d] = F(6) * (next - previous[d]);
      previous[d] = next;
    }
  }
  const F beta = alpha;
  const F gamma = -diagonal[0];
  diagonal[0] -= gamma;
  diagonal[m - 1] -= alpha * beta / gamma;

  constexpr F tiny = default_eps<F>() * F(4);
  if ( !(math::fabs(diagonal[0]) > tiny) ) {
    if ( info ) info->status = build_status::singular_system;
    return {};
  }
  diagonal[0] = F(1) / diagonal[0];
  upper[0] *= diagonal[0];
  for ( usize i = 1; i < m; ++i ) {
    const F pivot = diagonal[i] - lower[i - 1] * upper[i - 1];
    if ( !(math::fabs(pivot) > tiny) ) {
      if ( info ) info->status = build_status::singular_system;
      return {};
    }
    diagonal[i] = F(1) / pivot;
    if ( i + 1 < m ) upper[i] *= diagonal[i];
  }
  auto solve_factored = [&](auto *values) noexcept {
    values[0] *= diagonal[0];
    for ( usize i = 1; i < m; ++i ) values[i] = (values[i] - values[i - 1] * lower[i - 1]) * diagonal[i];
    for ( usize i = m - 1; i-- > 0; ) values[i] -= values[i + 1] * upper[i];
  };
  solve_factored(rhs.data());
  vector<F> z(m, F(0));
  z.set_size(m);
  z[0] = gamma;
  z[m - 1] = alpha;
  solve_factored(z.data());
  const F denominator = F(1) + z[0] + beta * z[m - 1] / gamma;
  vec<F, D> correction{};
  for ( usize d = 0; d < D; ++d ) correction[d] = (rhs[0][d] + beta * rhs[m - 1][d] / gamma) / denominator;
  for ( usize i = 0; i < m; ++i ) rhs[i] -= correction * z[i];

  const F sixth = F(1) / F(6);
  for ( usize i = 0; i < m; ++i ) {
    const F h = ts[i + 1] - ts[i];
    const F inverse_h = F(1) / h;
    const vec<F, D> &moment0 = rhs[i];
    const vec<F, D> &moment1 = i + 1 < m ? rhs[i + 1] : rhs[0];
    for ( usize d = 0; d < D; ++d ) {
      out.curve.seg[i].a[d] = points[i][d];
      out.curve.seg[i].b[d] = (points[i + 1][d] - points[i][d]) * inverse_h - h * (F(2) * moment0[d] + moment1[d]) * sixth;
      out.curve.seg[i].c[d] = F(0.5) * moment0[d];
      out.curve.seg[i].d[d] = (moment1[d] - moment0[d]) * inverse_h * sixth;
    }
  }
  out.period = ts[n - 1] - ts[0];
  if ( info ) info->status = build_status::ok;
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline vec<F, D>
evaluate(const closed_cubic_curve_nd<F, D> &s, F t) noexcept
{
  if ( s.curve.ts.size() < 2 ) return {};
  return evaluate<F, D>(s.curve, __impl_piecewise_1d::map_periodic<F>(t, s.curve.ts[0], s.curve.ts[s.curve.ts.size() - 1]));
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline vec<F, D>
evaluate(const closed_cubic_curve_nd<F, D> &s, F t, spline_cursor &cursor) noexcept
{
  vec<F, D> out{};
  const usize n = s.curve.ts.size();
  if ( n < 2 ) return out;
  const F mapped = __impl_piecewise_1d::map_periodic<F>(t, s.curve.ts[0], s.curve.ts[n - 1]);
  if ( mapped <= s.curve.ts[0] ) return s.curve.seg[0].a;
  const usize segment = __impl_splines_bits::locate_segment<F>(s.curve.ts.data(), n, mapped, cursor.segment);
  const auto &polynomial = s.curve.seg[segment];
  __spline_arch::curve_horner(polynomial.a.data, polynomial.b.data, polynomial.c.data, polynomial.d.data, mapped - s.curve.ts[segment],
                              out.data, D);
  return out;
}

template<ieee754_floating F, usize D> struct packed_cubic_curve_nd {
  vector<F> ts;
  vector<F> coeff;
  mutable usize last_hit{ 0 };
  extrap mode{ extrap::linear_continue };
};

template<ieee754_floating F, usize D>
[[nodiscard]] inline spline_domain<F>
domain(const packed_cubic_curve_nd<F, D> &s) noexcept
{
  return s.ts.size() ? spline_domain<F>{ s.ts[0], s.ts[s.ts.size() - 1], true } : spline_domain<F>{};
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline packed_cubic_curve_nd<F, D>
pack(const cubic_curve_nd<F, D> &source) noexcept
{
  packed_cubic_curve_nd<F, D> out{};
  out.mode = source.mode;
  __impl_curve_nd::copy_array(out.ts, source.ts.data(), source.ts.size());
  const usize count = source.seg.size() * 4 * D;
  out.coeff.reserve(count);
  out.coeff.set_size(count);
  for ( usize i = 0; i < source.seg.size(); ++i ) {
    F *packed = out.coeff.data() + i * 4 * D;
    __builtin_memcpy(packed, source.seg[i].a.data, D * sizeof(F));
    __builtin_memcpy(packed + D, source.seg[i].b.data, D * sizeof(F));
    __builtin_memcpy(packed + 2 * D, source.seg[i].c.data, D * sizeof(F));
    __builtin_memcpy(packed + 3 * D, source.seg[i].d.data, D * sizeof(F));
  }
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline packed_cubic_curve_nd<F, D>
make_packed_cubic_curve(raw_slice<const F> ts, const vec<F, D> *points, usize n, bc_kind bc = bc_kind::natural, vec<F, D> left_slope = {},
                        vec<F, D> right_slope = {}, build_info<F> *info = nullptr) noexcept
{
  auto curve = make_cubic_curve<F, D>(ts, points, n, bc, left_slope, right_slope, info);
  return pack<F, D>(curve);
}

template<ieee754_floating F, usize D>
[[nodiscard, gnu::flatten]] inline vec<F, D>
evaluate(const packed_cubic_curve_nd<F, D> &s, F t) noexcept
{
  vec<F, D> out{};
  const usize n = s.ts.size();
  if ( n < 2 ) return out;
  const F *ts = s.ts.data();
  usize segment = 0;
  if ( t <= ts[0] ) {
    if ( s.mode == extrap::error_value ) return out;
    if ( s.mode == extrap::clamp_to_endpoints ) {
      for ( usize d = 0; d < D; ++d ) out[d] = s.coeff[d];
      return out;
    }
    const F dt = t - ts[0];
    for ( usize d = 0; d < D; ++d ) out[d] = math::fma<F>(s.coeff[D + d], dt, s.coeff[d]);
    return out;
  } else if ( t >= ts[n - 1] ) {
    segment = n - 2;
    const F *p = s.coeff.data() + segment * 4 * D;
    const F h = ts[n - 1] - ts[n - 2];
    __spline_arch::packed_curve_horner(p, h, out.data, D);
    if ( s.mode == extrap::error_value ) return {};
    if ( s.mode == extrap::clamp_to_endpoints ) return out;
    const F dt = t - ts[n - 1];
    for ( usize d = 0; d < D; ++d ) {
      const F slope = math::fma<F>(F(3) * p[3 * D + d], h * h, math::fma<F>(F(2) * p[2 * D + d], h, p[D + d]));
      out[d] = math::fma<F>(slope, dt, out[d]);
    }
    return out;
  } else {
    segment = __impl_splines_bits::locate_segment<F>(ts, n, t, s.last_hit);
  }
  const F *p = s.coeff.data() + segment * 4 * D;
  const F u = t - ts[segment];
  __spline_arch::packed_curve_horner(p, u, out.data, D);
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline vec<F, D>
evaluate(const packed_cubic_curve_nd<F, D> &s, F t, spline_cursor &cursor) noexcept
{
  vec<F, D> out{};
  const usize n = s.ts.size();
  if ( n < 2 ) return out;
  const F *ts = s.ts.data();
  if ( t <= ts[0] ) {
    if ( s.mode == extrap::error_value ) return out;
    if ( s.mode == extrap::clamp_to_endpoints ) {
      for ( usize d = 0; d < D; ++d ) out[d] = s.coeff[d];
      return out;
    }
    const F dt = t - ts[0];
    for ( usize d = 0; d < D; ++d ) out[d] = math::fma<F>(s.coeff[D + d], dt, s.coeff[d]);
    return out;
  }
  if ( t >= ts[n - 1] ) {
    if ( s.mode == extrap::error_value ) return out;
    const usize segment = n - 2;
    const F *polynomial = s.coeff.data() + segment * 4 * D;
    const F width = ts[n - 1] - ts[segment];
    __spline_arch::packed_curve_horner(polynomial, width, out.data, D);
    if ( s.mode == extrap::clamp_to_endpoints ) return out;
    const F dt = t - ts[n - 1];
    for ( usize d = 0; d < D; ++d ) {
      const F slope
          = math::fma<F>(F(3) * polynomial[3 * D + d], width * width, math::fma<F>(F(2) * polynomial[2 * D + d], width, polynomial[D + d]));
      out[d] = math::fma<F>(slope, dt, out[d]);
    }
    return out;
  }
  const usize segment = __impl_splines_bits::locate_segment<F>(ts, n, t, cursor.segment);
  __spline_arch::packed_curve_horner(s.coeff.data() + segment * 4 * D, t - ts[segment], out.data, D);
  return out;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// curve differential and parameter helpers

namespace __impl_curve_extensions
{
template<ieee754_floating F, usize D>
[[nodiscard, gnu::always_inline]] inline const curve_seg<F, D> *
derivative_segment(const cubic_curve_nd<F, D> &c, F t, F &u, bool &outside) noexcept
{
  const usize n = c.ts.size();
  if ( n < 2 ) return nullptr;
  const F *ts = c.ts.data();
  const F lo = ts[0], hi = ts[n - 1];
  if ( t > lo && t < hi ) {
    const usize i = __impl_splines_bits::locate_segment(ts, n, t, c.last_hit);
    u = t - ts[i];
    outside = false;
    return c.seg.data() + i;
  }
  outside = t < lo || t > hi;
  if ( outside && c.mode != extrap::linear_continue ) return nullptr;
  const usize i = t >= hi ? n - 2 : 0;
  u = t < lo ? F(0) : (t > hi ? hi : t) - ts[i];
  return c.seg.data() + i;
}

template<ieee754_floating F, usize D>
[[nodiscard, gnu::always_inline]] inline vec<F, D>
segment_first(const curve_seg<F, D> &p, F u) noexcept
{
  vec<F, D> out{};
  for ( usize d = 0; d < D; ++d ) out[d] = math::fma<F>(math::fma<F>(F(3) * p.d[d], u, F(2) * p.c[d]), u, p.b[d]);
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard, gnu::always_inline]] inline vec<F, D>
segment_second(const curve_seg<F, D> &p, F u) noexcept
{
  vec<F, D> out{};
  for ( usize d = 0; d < D; ++d ) out[d] = math::fma<F>(F(6) * p.d[d], u, F(2) * p.c[d]);
  return out;
}

};      // namespace __impl_curve_extensions

template<ieee754_floating F, usize D>
[[nodiscard]] inline vec<F, D>
derivative(const cubic_curve_nd<F, D> &c, F t, u32 order = 1) noexcept
{
  if ( order == 0 ) return evaluate<F, D>(c, t);
  if ( order > 3 ) return {};
  F u;
  bool outside;
  const auto *p = __impl_curve_extensions::derivative_segment(c, t, u, outside);
  if ( !p || (outside && order != 1) ) return {};
  if ( order == 1 ) return __impl_curve_extensions::segment_first(*p, u);
  if ( order == 2 ) return __impl_curve_extensions::segment_second(*p, u);
  return F(6) * p->d;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline F
speed(const cubic_curve_nd<F, D> &c, F t) noexcept
{
  F u;
  bool outside;
  const auto *p = __impl_curve_extensions::derivative_segment(c, t, u, outside);
  if ( !p ) return F(0);
  const auto d = __impl_curve_extensions::segment_first(*p, u);
  F sum = F(0);
  for ( usize i = 0; i < D; ++i ) sum = math::fma<F>(d[i], d[i], sum);
  return F(math::fsqrt(sum));
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline vec<F, D>
tangent(const cubic_curve_nd<F, D> &c, F t) noexcept
{
  auto out = derivative<F, D>(c, t, 1);
  F squared = F(0);
  for ( usize i = 0; i < D; ++i ) squared = math::fma<F>(out[i], out[i], squared);
  if ( squared > F(0) ) {
    const F inverse = F(1) / F(math::fsqrt(squared));
    for ( usize i = 0; i < D; ++i ) out[i] *= inverse;
  }
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline F
curvature(const cubic_curve_nd<F, D> &c, F t) noexcept
{
  F u;
  bool outside;
  const auto *p = __impl_curve_extensions::derivative_segment(c, t, u, outside);
  if ( !p ) return F(0);
  const auto d1 = __impl_curve_extensions::segment_first(*p, u);
  const auto d2 = outside ? vec<F, D>{} : __impl_curve_extensions::segment_second(*p, u);
  F a = F(0), b = F(0), cross2 = F(0);
  for ( usize i = 0; i < D; ++i ) {
    a = math::fma<F>(d1[i], d1[i], a);
    b = math::fma<F>(d1[i], d2[i], b);
  }
  for ( usize i = 0; i < D; ++i ) {
    const F value = a * d2[i] - b * d1[i];
    cross2 = math::fma<F>(value, value, cross2);
  }
  if ( !(a > F(0)) ) return F(0);
  return F(math::fsqrt(cross2)) / (a * a);
}

template<ieee754_floating F>
[[nodiscard]] inline F
torsion(const cubic_curve_nd<F, 3> &c, F t) noexcept
{
  F u;
  bool outside;
  const auto *p = __impl_curve_extensions::derivative_segment(c, t, u, outside);
  if ( !p || outside ) return F(0);
  const auto a = __impl_curve_extensions::segment_first(*p, u);
  const auto b = __impl_curve_extensions::segment_second(*p, u);
  const auto d = F(6) * p->d;
  const F cx = a[1] * b[2] - a[2] * b[1];
  const F cy = a[2] * b[0] - a[0] * b[2];
  const F cz = a[0] * b[1] - a[1] * b[0];
  const F denom = cx * cx + cy * cy + cz * cz;
  return denom > F(0) ? (cx * d[0] + cy * d[1] + cz * d[2]) / denom : F(0);
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline F
arc_length(const cubic_curve_nd<F, D> &c, F a, F b, usize intervals = 128) noexcept
{
  if ( a == b || c.ts.size() < 2 ) return F(0);
  F sign = F(1);
  if ( a > b ) {
    const F swap = a;
    a = b;
    b = swap;
    sign = F(-1);
  }
  if ( intervals < 2 ) intervals = 2;
  if ( intervals & 1 ) ++intervals;
  const F h = (b - a) / F(intervals);
  F sum = speed<F, D>(c, a) + speed<F, D>(c, b);
  for ( usize i = 1; i < intervals; ++i ) sum += (i & 1 ? F(4) : F(2)) * speed<F, D>(c, a + h * F(i));
  return sign * h * sum / F(3);
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline vector<F>
parameterize(const vec<F, D> *points, usize n, curve_parameterization method = curve_parameterization::chord_length) noexcept
{
  vector<F> out;
  if ( !points || n == 0 ) return out;
  out.reserve(n);
  out.set_size(n);
  out[0] = F(0);
  if ( method == curve_parameterization::uniform ) {
    for ( usize i = 1; i < n; ++i ) out[i] = out[i - 1] + F(1);
    return out;
  }
  for ( usize i = 1; i < n; ++i ) {
    F squared = F(0);
    for ( usize d = 0; d < D; ++d ) {
      const F delta = points[i][d] - points[i - 1][d];
      squared = math::fma<F>(delta, delta, squared);
    }
    F step = F(math::fsqrt(squared));
    if ( method == curve_parameterization::centripetal ) step = F(math::fsqrt(step));
    out[i] = out[i - 1] + step;
  }
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline vector<vec<F, D>>
sample_uniform_arc_length(const cubic_curve_nd<F, D> &c, usize count, usize integration_intervals = 128) noexcept
{
  vector<vec<F, D>> out;
  if ( count == 0 || c.ts.size() < 2 ) return out;
  out.reserve(count);
  const F lo = c.ts[0];
  const F hi = c.ts[c.ts.size() - 1];
  if ( count == 1 ) {
    out.emplace_back(evaluate<F, D>(c, lo));
    return out;
  }
  if ( integration_intervals < 2 ) integration_intervals = 2;

  struct node {
    F length, speed;
  };

  vector<node> nodes;
  nodes.reserve(integration_intervals + 1);
  const F step = (hi - lo) / F(integration_intervals);
  F left_speed = speed<F, D>(c, lo);
  F total = F(0);
  nodes.emplace_back(node{ total, left_speed });
  for ( usize interval = 0; interval < integration_intervals; ++interval ) {
    const F left = math::fma<F>(step, F(interval), lo);
    const F right = interval + 1 == integration_intervals ? hi : left + step;
    const F right_speed = speed<F, D>(c, right);
    const F midpoint_speed = speed<F, D>(c, F(0.5) * (left + right));
    total += (right - left) * (left_speed + F(4) * midpoint_speed + right_speed) / F(6);
    nodes.emplace_back(node{ total, right_speed });
    left_speed = right_speed;
  }

  // increasing targets share a forward scan even across zero length intervals
  out.emplace_back(evaluate<F, D>(c, lo));
  usize interval = 0;
  for ( usize i = 1; i + 1 < count; ++i ) {
    const F target = total * F(i) / F(count - 1);
    while ( interval + 1 < integration_intervals && nodes[interval + 1].length < target ) ++interval;
    const F left = math::fma<F>(step, F(interval), lo);
    const F right = interval + 1 == integration_intervals ? hi : left + step;
    const F local_target = target - nodes[interval].length;
    const F interval_length = nodes[interval + 1].length - nodes[interval].length;
    F parameter = interval_length > F(0) ? math::fma<F>(right - left, local_target / interval_length, left) : left;
    const F speed_left = nodes[interval].speed;
    for ( u32 iteration = 0; iteration < 3; ++iteration ) {
      const usize last = c.last_hit;
      const F speed_parameter = speed<F, D>(c, parameter);
      if ( !(speed_parameter > F(0)) ) break;
      const F width = parameter - left;
      const F partial = width * (speed_left + F(4) * speed<F, D>(c, F(0.5) * (left + parameter)) + speed_parameter) / F(6);
      F candidate = parameter - (partial - local_target) / speed_parameter;
      if ( candidate < left ) candidate = F(0.5) * (left + parameter);
      if ( candidate > right ) candidate = F(0.5) * (parameter + right);
      // a knot shared by two segments also needs a stable cursor
      const bool converged = candidate == parameter && last == c.last_hit;
      parameter = candidate;
      if ( converged ) break;
    }
    out.emplace_back(evaluate<F, D>(c, parameter));
  }
  out.emplace_back(evaluate<F, D>(c, hi));
  return out;
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline cubic_curve_nd<F, D>
make_smoothing_curve(raw_slice<const F> ts, const vec<F, D> *points, usize n, raw_slice<const F> weights, F lambda,
                     build_info<F> *info = nullptr) noexcept
{
  cubic_curve_nd<F, D> out{};
  if ( !points || ts.size() != n ) {
    if ( info ) info->status = build_status::size_mismatch;
    return out;
  }
  if ( n < 4 ) {
    if ( info ) info->status = build_status::too_few_points;
    return out;
  }
  if ( weights.size() != 0 && weights.size() != n ) {
    if ( info ) info->status = build_status::size_mismatch;
    return out;
  }
  for ( usize i = 0; i < weights.size(); ++i )
    if ( !(weights[i] > F(0)) ) {
      if ( info ) info->status = build_status::invalid_argument;
      return out;
    }
  if ( !__impl_splines_bits::strictly_increasing<F>(ts.ptr, n) ) {
    if ( info ) info->status = build_status::non_monotonic_x;
    return out;
  }
  if ( lambda == F(0) ) return make_cubic_curve<F, D>(ts, points, n, bc_kind::natural, {}, {}, info);

  const bool uniform_weights = weights.size() == 0;
  vector<F> values(n, F(0));
  values.set_size(n);
  for ( usize i = 0; i < n; ++i ) values[i] = points[i][0];
  __impl_smoothing::reinsch_workspace<F> workspace;
  __impl_smoothing::reinsch_precompute<F>(workspace, ts.ptr, values.data(), weights.ptr, uniform_weights, n);

  F smoothing = lambda;
  if ( lambda < F(0) ) {
    const F phi = (math::fsqrt(F(5)) - F(1)) * F(0.5);
    F lo = F(-12), hi = F(12);
    F left = hi - phi * (hi - lo);
    F right = lo + phi * (hi - lo);
    auto score = [&](F log_lambda) noexcept -> F {
      const F candidate = math::mk::exp_ns::exp10<F>(log_lambda);
      if ( !__impl_smoothing::reinsch_factor_lambda<F>(workspace, n, candidate) ) return F(1e30);
      F total_rss = F(0);
      for ( usize d = 0; d < D; ++d ) {
        for ( usize i = 0; i < n; ++i ) values[i] = points[i][d];
        __impl_smoothing::reinsch_update_rhs<F>(workspace, values.data(), n);
        F rss = F(0);
        __impl_smoothing::reinsch_apply_factored<F>(workspace, values.data(), n, candidate, &rss);
        total_rss += rss;
      }
      const F trace = __impl_smoothing::reinsch_trace_inverse_m<F>(workspace, n);
      return __impl_smoothing::gcv_score<F>(total_rss, candidate, trace, n);
    };
    F left_score = score(left);
    F right_score = score(right);
    usize iterations = 0;
    for ( ; iterations < 60 && hi - lo >= F(1e-3); ++iterations ) {
      if ( left_score < right_score ) {
        hi = right;
        right = left;
        right_score = left_score;
        left = hi - phi * (hi - lo);
        left_score = score(left);
      } else {
        lo = left;
        left = right;
        left_score = right_score;
        right = lo + phi * (hi - lo);
        right_score = score(right);
      }
    }
    smoothing = math::mk::exp_ns::exp10<F>(F(0.5) * (lo + hi));
    if ( info ) info->n_iterations = iterations + 2;
  }

  if ( !__impl_smoothing::reinsch_factor_lambda<F>(workspace, n, smoothing) ) {
    if ( info ) info->status = build_status::singular_system;
    return out;
  }
  vector<vec<F, D>> smoothed(n, vec<F, D>{});
  smoothed.set_size(n);
  F total_rss = F(0);
  for ( usize d = 0; d < D; ++d ) {
    for ( usize i = 0; i < n; ++i ) values[i] = points[i][d];
    __impl_smoothing::reinsch_update_rhs<F>(workspace, values.data(), n);
    F rss = F(0);
    __impl_smoothing::reinsch_apply_factored<F>(workspace, values.data(), n, smoothing, &rss);
    total_rss += rss;
    for ( usize i = 0; i < n; ++i ) smoothed[i][d] = workspace.y_hat[i];
  }
  build_info<F> cubic_info{};
  out = make_cubic_curve<F, D>(ts, smoothed.data(), n, bc_kind::natural, {}, {}, &cubic_info);
  if ( info ) {
    info->status = cubic_info.status;
    info->residual = lambda < F(0) ? smoothing : total_rss;
    if ( cubic_info.status != build_status::ok ) {
      info->n_iterations = 0;
    }
  }
  return out;
}

};      // namespace splines
};      // namespace math
};      // namespace micron
