//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// tensor-product B-spline and NURBS surfaces/manifolds

#include "../../slice.hpp"
#include "../../types.hpp"
#include "../../vector/vector.hpp"
#include "../matrix/mat.hpp"
#include "../quants/vec.hpp"
#include "bspline_helpers.hpp"
#include "curve_extensions.hpp"
#include "policies.hpp"

namespace micron
{
namespace math
{
namespace splines
{

template<ieee754_floating F, typename V, usize P>
  requires(P >= 2 && P <= 4)
struct tensor_bspline {
  u32 degree[P]{};
  vector<F> knots[P];
  vector<F> __basis_inverse[P];
  usize shape[P]{};
  vector<V> ctrl;
  mutable usize last_hit[P]{};
  extension_mode mode[P]{};
};

template<ieee754_floating F, typename V, usize P>
  requires(P >= 2 && P <= 4)
struct tensor_nurbs {
  u32 degree[P]{};
  vector<F> knots[P];
  vector<F> __basis_inverse[P];
  usize shape[P]{};
  vector<V> ctrl;
  vector<F> weights;
  mutable usize last_hit[P]{};
  extension_mode mode[P]{};
};

template<ieee754_floating F, typename V, usize P>
inline void
rebuild_basis_cache(tensor_bspline<F, V, P> &s) noexcept
{
  for ( usize axis = 0; axis < P; ++axis )
    __impl_bspline::prepare_basis_inverse<F>(s.knots[axis].data(), s.shape[axis], s.degree[axis], s.__basis_inverse[axis]);
}

template<ieee754_floating F, typename V, usize P>
inline void
rebuild_basis_cache(tensor_nurbs<F, V, P> &s) noexcept
{
  for ( usize axis = 0; axis < P; ++axis )
    __impl_bspline::prepare_basis_inverse<F>(s.knots[axis].data(), s.shape[axis], s.degree[axis], s.__basis_inverse[axis]);
}

template<ieee754_floating F, typename V, usize P>
inline void
invalidate_basis_cache(tensor_bspline<F, V, P> &s) noexcept
{
  for ( usize axis = 0; axis < P; ++axis ) s.__basis_inverse[axis].set_size(0);
}

template<ieee754_floating F, typename V, usize P>
inline void
invalidate_basis_cache(tensor_nurbs<F, V, P> &s) noexcept
{
  for ( usize axis = 0; axis < P; ++axis ) s.__basis_inverse[axis].set_size(0);
}

namespace __impl_tensor_splines
{

template<typename V, ieee754_floating F>
[[gnu::always_inline]] inline void
scaled_add(V &out, const V &value, F scale) noexcept
{
  out += value * scale;
}

template<ieee754_floating F>
[[gnu::always_inline]] inline void
scaled_add(F &out, F value, F scale) noexcept
{
  out = math::fma<F>(value, scale, out);
}

template<typename V, ieee754_floating F>
[[gnu::always_inline]] inline void
scale_in_place(V &out, F scale) noexcept
{
  out *= scale;
}

template<ieee754_floating F>
[[gnu::always_inline]] inline void
scale_in_place(F &out, F scale) noexcept
{
  out *= scale;
}

template<ieee754_floating F, usize P>
[[nodiscard]] inline bool
validate_axes(const raw_slice<const F> (&knots)[P], const usize (&shape)[P], const u32 (&degree)[P], usize &total) noexcept
{
  total = 1;
  for ( usize axis = 0; axis < P; ++axis ) {
    if ( !__impl_bspline_helpers::valid_knots<F>(knots[axis], shape[axis], degree[axis]) ) return false;
    if ( shape[axis] != 0 && total > usize(-1) / shape[axis] ) return false;
    total *= shape[axis];
  }
  return true;
}

template<ieee754_floating F, usize P>
[[nodiscard, gnu::noinline]] inline bool
prepare_basis(const u32 (&degree)[P], const vector<F> (&knots)[P], const usize (&shape)[P], const extension_mode (&mode)[P],
              const vector<F> (&inverse)[P], usize (&last)[P], const F *coords, const u32 *orders, usize (&span)[P],
              F (&values)[P][bspline_max_degree + 1]) noexcept
{
  for ( usize axis = 0; axis < P; ++axis ) {
    const F original = coords[axis];
    const F lo = knots[axis][degree[axis]];
    const F hi = knots[axis][shape[axis]];
    const bool outside = __impl_curve_extensions::outside_domain<F>(original, lo, hi);
    const u32 requested_order = orders ? orders[axis] : 0;
    if ( outside && mode[axis] == extension_mode::zero ) return false;
    if ( outside && mode[axis] == extension_mode::clamp && requested_order != 0 ) {
      for ( u32 j = 0; j <= degree[axis]; ++j ) values[axis][j] = F(0);
      span[axis] = original < lo ? degree[axis] : shape[axis] - 1;
      continue;
    }
    const F x = outside ? __impl_curve_extensions::map_parameter<F>(original, lo, hi, mode[axis]) : original;
    span[axis] = __impl_bspline::bspline_span<F>(knots[axis].data(), shape[axis], degree[axis], x, last[axis]);
    if ( outside && mode[axis] == extension_mode::linear ) {
      if ( requested_order > 1 ) {
        for ( u32 j = 0; j <= degree[axis]; ++j ) values[axis][j] = F(0);
        continue;
      }
      F derivatives[2][bspline_max_degree + 1];
      // reciprocal rounding can turn an exactly cancelling extrapolated weight into a small divisor
      __impl_bspline_helpers::local_basis_derivatives<F>(knots[axis].data(), span[axis], degree[axis], x, 1, derivatives);
      for ( u32 j = 0; j <= degree[axis]; ++j )
        values[axis][j] = requested_order == 1 ? derivatives[1][j] : math::fma<F>(original - x, derivatives[1][j], derivatives[0][j]);
    } else if ( requested_order != 0 ) {
      F derivatives[bspline_max_degree + 1][bspline_max_degree + 1];
      const u32 order = requested_order <= degree[axis] ? requested_order : degree[axis];
      if ( order == 1 )
        __impl_bspline_helpers::local_basis_first<F>(knots[axis].data(), shape[axis], span[axis], degree[axis], x, inverse[axis],
                                                     derivatives[0], derivatives[1]);
      else
        __impl_bspline_helpers::local_basis_derivatives<F>(knots[axis].data(), span[axis], degree[axis], x, order, derivatives);
      const F sign = mode[axis] == extension_mode::reflect
                         ? __impl_curve_extensions::reflection_derivative_sign<F>(original, lo, hi, requested_order)
                         : F(1);
      for ( u32 j = 0; j <= degree[axis]; ++j )
        values[axis][j] = requested_order <= degree[axis] ? sign * derivatives[requested_order][j] : F(0);
    } else {
      __impl_bspline::bspline_basis_cached<F>(knots[axis].data(), shape[axis], span[axis], degree[axis], x, inverse[axis], values[axis]);
    }
  }
  return true;
}

template<ieee754_floating F, usize P, typename S>
[[nodiscard, gnu::always_inline]] inline bool
prepare_cubic(const S &s, const F *coords, usize (&span)[P], F (&values)[P][4]) noexcept
{
  for ( usize axis = 0; axis < P; ++axis ) {
    const F *u = s.knots[axis].data();
    const usize n = s.shape[axis];
    const F x = coords[axis];
    if ( s.degree[axis] != 3 || s.__basis_inverse[axis].size() != (n - 3) * __impl_bspline::basis_inverse_width(3)
         || !(x > u[3] && x < u[n]) )
      return false;
    const usize k = 3 + __impl_splines_bits::search_intervals(u + 3, n - 3, x);
    span[axis] = s.last_hit[axis] = k;
    const F *inv = __impl_bspline::basis_inverse_for<F>(s.__basis_inverse[axis], k, 3);
    __impl_bspline::bspline_basis_fixed_prepared<3, F>(u, k, x, inv, values[axis]);
  }
  return true;
}

template<usize Axis, u32 Fixed, typename V, ieee754_floating F, usize P, typename Rows>
[[gnu::always_inline]] inline void
contract_axis(V &out, const u32 (&degree)[P], const usize (&shape)[P], const usize (&span)[P], const Rows &values, const V *ctrl,
              const F *weights, F *weight_sum, usize offset, F scale) noexcept
{
  const u32 p = Fixed ? Fixed : degree[Axis];
  const usize first = offset * shape[Axis] + (span[Axis] - p);
  for ( u32 j = 0; j <= p; ++j ) {
    F coefficient = Axis ? scale * values[Axis][j] : values[Axis][j];
    const usize index = first + j;
    if constexpr ( Axis + 1 == P ) {
      if ( weights ) coefficient *= weights[index];
      scaled_add<V, F>(out, ctrl[index], coefficient);
      if ( weight_sum ) *weight_sum += coefficient;
    } else {
      contract_axis<Axis + 1, Fixed>(out, degree, shape, span, values, ctrl, weights, weight_sum, index, coefficient);
    }
  }
}

template<typename V, ieee754_floating F, usize P, typename Rows>
[[nodiscard]] inline V
contract(const u32 (&degree)[P], const usize (&shape)[P], const usize (&span)[P], const Rows &values, const V *ctrl, const F *weights,
         F *weight_sum = nullptr) noexcept
{
  V out{};
  bool cubic = true;
  for ( usize axis = 0; axis < P; ++axis ) cubic &= degree[axis] == 3;
  if ( cubic )
    contract_axis<0, 3>(out, degree, shape, span, values, ctrl, weights, weight_sum, 0, F(1));
  else
    contract_axis<0, 0>(out, degree, shape, span, values, ctrl, weights, weight_sum, 0, F(1));
  return out;
}

template<typename V, ieee754_floating F, usize P, typename S>
[[nodiscard, gnu::noinline]] inline V
evaluate_general(const S &s, const F *coords, const F *weights, F *weight_sum) noexcept
{
  usize span[P];
  F values[P][bspline_max_degree + 1];
  if ( !prepare_basis<F, P>(s.degree, s.knots, s.shape, s.mode, s.__basis_inverse, s.last_hit, coords, nullptr, span, values) ) return {};
  return contract<V, F, P>(s.degree, s.shape, span, values, s.ctrl.data(), weights, weight_sum);
}

template<typename V, ieee754_floating F, usize P, typename S>
[[nodiscard, gnu::always_inline]] inline V
evaluate_value(const S &s, const F *coords, const F *weights, F *weight_sum) noexcept
{
  usize span[P];
  F values[P][4];
  if ( !prepare_cubic<F, P>(s, coords, span, values) ) return evaluate_general<V, F, P>(s, coords, weights, weight_sum);
  V out{};
  contract_axis<0, 3>(out, s.degree, s.shape, span, values, s.ctrl.data(), weights, weight_sum, 0, F(1));
  return out;
}

};      // namespace __impl_tensor_splines

template<ieee754_floating F, typename V, usize P>
[[nodiscard]] inline tensor_bspline<F, V, P>
make_tensor_bspline(const raw_slice<const F> (&knots)[P], const usize (&shape)[P], const u32 (&degree)[P], raw_slice<const V> ctrl,
                    build_info<F> *info = nullptr) noexcept
{
  tensor_bspline<F, V, P> out{};
  usize total = 0;
  if ( !__impl_tensor_splines::validate_axes<F, P>(knots, shape, degree, total) ) {
    if ( info ) info->status = build_status::invalid_argument;
    return out;
  }
  if ( ctrl.size() != total ) {
    if ( info ) info->status = build_status::size_mismatch;
    return out;
  }
  for ( usize axis = 0; axis < P; ++axis ) {
    out.degree[axis] = degree[axis];
    out.shape[axis] = shape[axis];
    out.mode[axis] = extension_mode::clamp;
    out.knots[axis].reserve(knots[axis].size());
    for ( usize i = 0; i < knots[axis].size(); ++i ) out.knots[axis].emplace_back(knots[axis][i]);
    __impl_bspline::prepare_basis_inverse<F>(out.knots[axis].data(), shape[axis], degree[axis], out.__basis_inverse[axis]);
  }
  out.ctrl.reserve(total);
  for ( usize i = 0; i < total; ++i ) out.ctrl.emplace_back(ctrl[i]);
  if ( info ) info->status = build_status::ok;
  return out;
}

template<ieee754_floating F, typename V, usize P>
[[nodiscard]] inline tensor_nurbs<F, V, P>
make_tensor_nurbs(const raw_slice<const F> (&knots)[P], const usize (&shape)[P], const u32 (&degree)[P], raw_slice<const V> ctrl,
                  raw_slice<const F> weights, build_info<F> *info = nullptr) noexcept
{
  tensor_nurbs<F, V, P> out{};
  usize total = 0;
  if ( !__impl_tensor_splines::validate_axes<F, P>(knots, shape, degree, total) ) {
    if ( info ) info->status = build_status::invalid_argument;
    return out;
  }
  if ( ctrl.size() != total || weights.size() != total ) {
    if ( info ) info->status = build_status::size_mismatch;
    return out;
  }
  for ( usize i = 0; i < total; ++i )
    if ( !(weights[i] > F(0)) ) {
      if ( info ) info->status = build_status::invalid_argument;
      return out;
    }
  for ( usize axis = 0; axis < P; ++axis ) {
    out.degree[axis] = degree[axis];
    out.shape[axis] = shape[axis];
    out.mode[axis] = extension_mode::clamp;
    out.knots[axis].reserve(knots[axis].size());
    for ( usize i = 0; i < knots[axis].size(); ++i ) out.knots[axis].emplace_back(knots[axis][i]);
    __impl_bspline::prepare_basis_inverse<F>(out.knots[axis].data(), shape[axis], degree[axis], out.__basis_inverse[axis]);
  }
  out.ctrl.reserve(total);
  out.weights.reserve(total);
  for ( usize i = 0; i < total; ++i ) {
    out.ctrl.emplace_back(ctrl[i]);
    out.weights.emplace_back(weights[i]);
  }
  if ( info ) info->status = build_status::ok;
  return out;
}

template<ieee754_floating F, typename V, usize P>
[[nodiscard, gnu::flatten]] inline V
evaluate(const tensor_bspline<F, V, P> &s, const F *coords) noexcept
{
  if ( s.ctrl.size() == 0 || !coords ) return {};
  return __impl_tensor_splines::evaluate_value<V, F, P>(s, coords, nullptr, nullptr);
}

template<ieee754_floating F, typename V, usize P>
[[nodiscard, gnu::flatten]] inline V
evaluate(const tensor_nurbs<F, V, P> &s, const F *coords) noexcept
{
  if ( s.ctrl.size() == 0 || !coords ) return {};
  F denominator = F(0);
  V out = __impl_tensor_splines::evaluate_value<V, F, P>(s, coords, s.weights.data(), &denominator);
  if ( denominator != F(0) ) __impl_tensor_splines::scale_in_place<V, F>(out, F(1) / denominator);
  return out;
}

template<ieee754_floating F, typename V, usize P>
inline void
evaluate(const tensor_bspline<F, V, P> &s, const F *__restrict__ coords, V *__restrict__ out, usize count) noexcept
{
  for ( usize i = 0; i < count; ++i ) out[i] = evaluate<F, V, P>(s, coords + i * P);
}

template<ieee754_floating F, typename V, usize P>
inline void
evaluate(const tensor_nurbs<F, V, P> &s, const F *__restrict__ coords, V *__restrict__ out, usize count) noexcept
{
  for ( usize i = 0; i < count; ++i ) out[i] = evaluate<F, V, P>(s, coords + i * P);
}

template<ieee754_floating F, typename V, usize P>
[[nodiscard]] inline V
partial_derivative(const tensor_bspline<F, V, P> &s, const F *coords, const u32 *orders) noexcept
{
  if ( s.ctrl.size() == 0 || !coords || !orders ) return {};
  usize span[P];
  F values[P][bspline_max_degree + 1];
  if ( !__impl_tensor_splines::prepare_basis<F, P>(s.degree, s.knots, s.shape, s.mode, s.__basis_inverse, s.last_hit, coords, orders, span,
                                                   values) )
    return {};
  return __impl_tensor_splines::contract<V, F, P>(s.degree, s.shape, span, values, s.ctrl.data(), nullptr);
}

template<ieee754_floating F, typename V, usize P>
[[nodiscard]] inline V
partial_derivative(const tensor_nurbs<F, V, P> &s, const F *coords, usize axis) noexcept
{
  if ( s.ctrl.size() == 0 || !coords || axis >= P ) return {};
  usize span[P];
  F base[P][bspline_max_degree + 1];
  F deriv[P][bspline_max_degree + 1];
  u32 orders[P]{};
  if ( !__impl_tensor_splines::prepare_basis<F, P>(s.degree, s.knots, s.shape, s.mode, s.__basis_inverse, s.last_hit, coords, nullptr, span,
                                                   base) )
    return {};
  orders[axis] = 1;
  if ( !__impl_tensor_splines::prepare_basis<F, P>(s.degree, s.knots, s.shape, s.mode, s.__basis_inverse, s.last_hit, coords, orders, span,
                                                   deriv) )
    return {};
  F weight = F(0), weight_deriv = F(0);
  V value = __impl_tensor_splines::contract<V, F, P>(s.degree, s.shape, span, base, s.ctrl.data(), s.weights.data(), &weight);
  V value_deriv = __impl_tensor_splines::contract<V, F, P>(s.degree, s.shape, span, deriv, s.ctrl.data(), s.weights.data(), &weight_deriv);
  if ( weight == F(0) ) return {};
  __impl_tensor_splines::scale_in_place<V, F>(value_deriv, F(1) / weight);
  __impl_tensor_splines::scaled_add<V, F>(value_deriv, value, -weight_deriv / (weight * weight));
  return value_deriv;
}

template<ieee754_floating F, usize P>
[[nodiscard]] inline vec<F, P>
gradient(const tensor_bspline<F, F, P> &s, const F *coords) noexcept
{
  vec<F, P> out{};
  if ( s.ctrl.size() == 0 || !coords ) return out;
  usize span[P];
  F values[P][bspline_max_degree + 1], first[P][bspline_max_degree + 1];
  const F *rows[P];
  for ( usize axis = 0; axis < P; ++axis ) {
    const F *u = s.knots[axis].data();
    const u32 p = s.degree[axis];
    const usize n = s.shape[axis];
    const F x = coords[axis];
    if ( x < u[p] || x > u[n] ) {
      for ( usize d = 0; d < P; ++d ) {
        u32 orders[P]{};
        orders[d] = 1;
        out[d] = partial_derivative<F, F, P>(s, coords, orders);
      }
      return out;
    }
    span[axis] = __impl_bspline::bspline_span<F>(u, n, p, x, s.last_hit[axis]);
    __impl_bspline_helpers::local_basis_first<F>(u, n, span[axis], p, x, s.__basis_inverse[axis], values[axis], first[axis]);
    rows[axis] = values[axis];
  }
  for ( usize axis = 0; axis < P; ++axis ) {
    rows[axis] = first[axis];
    out[axis] = __impl_tensor_splines::contract<F, F, P>(s.degree, s.shape, span, rows, s.ctrl.data(), nullptr);
    rows[axis] = values[axis];
  }
  return out;
}

template<ieee754_floating F, usize P>
[[nodiscard]] inline mat<F, P, P>
hessian(const tensor_bspline<F, F, P> &s, const F *coords) noexcept
{
  mat<F, P, P> out{};
  // TODO: compute basis rows through second order once per axis for the whole hessian
  for ( usize row = 0; row < P; ++row )
    for ( usize col = row; col < P; ++col ) {
      u32 orders[P]{};
      ++orders[row];
      ++orders[col];
      const F value = partial_derivative<F, F, P>(s, coords, orders);
      out.at(row, col) = value;
      out.at(col, row) = value;
    }
  return out;
}

template<ieee754_floating F>
[[nodiscard]] inline vec<F, 3>
surface_normal(const tensor_bspline<F, vec<F, 3>, 2> &s, const F *coords) noexcept
{
  const u32 du[2] = { 1, 0 };
  const u32 dv[2] = { 0, 1 };
  const auto a = partial_derivative<F, vec<F, 3>, 2>(s, coords, du);
  const auto b = partial_derivative<F, vec<F, 3>, 2>(s, coords, dv);
  vec<F, 3> out{ a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
  const F squared = out[0] * out[0] + out[1] * out[1] + out[2] * out[2];
  if ( squared > F(0) ) out *= F(1) / F(math::fsqrt(squared));
  return out;
}

template<ieee754_floating F>
[[nodiscard]] inline vec<F, 3>
surface_normal(const tensor_nurbs<F, vec<F, 3>, 2> &s, const F *coords) noexcept
{
  const auto a = partial_derivative<F, vec<F, 3>, 2>(s, coords, 0);
  const auto b = partial_derivative<F, vec<F, 3>, 2>(s, coords, 1);
  vec<F, 3> out{ a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
  const F squared = out[0] * out[0] + out[1] * out[1] + out[2] * out[2];
  if ( squared > F(0) ) out *= F(1) / F(math::fsqrt(squared));
  return out;
}

};      // namespace splines
};      // namespace math
};      // namespace micron
