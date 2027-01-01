//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// explicit sorted, stateless, cursor, and common query helpers

#include "../../types.hpp"
#include "bits/impl.hpp"
#include "bits/kernels.hpp"
#include "bits/sorted.hpp"
#include "bspline.hpp"
#include "cubic_1d.hpp"
#include "curve_nd.hpp"
#include "linear_1d.hpp"
#include "nearest_1d.hpp"
#include "policies.hpp"

namespace micron
{
namespace math
{
namespace splines
{

template<typename S>
  requires requires(const S &s) {
    s.xs.size();
    s.xs[0];
  }
[[nodiscard]] inline auto
domain(const S &s) noexcept
{
  using F = typename decltype(s.xs)::value_type;
  return s.xs.size() ? spline_domain<F>{ s.xs[0], s.xs[s.xs.size() - 1], true } : spline_domain<F>{};
}

template<typename S>
  requires requires(const S &s) {
    s.ts.size();
    s.ts[0];
  }
[[nodiscard]] inline auto
domain(const S &s) noexcept
{
  using F = typename decltype(s.ts)::value_type;
  return s.ts.size() ? spline_domain<F>{ s.ts[0], s.ts[s.ts.size() - 1], true } : spline_domain<F>{};
}

template<ieee754_floating F>
[[nodiscard]] inline spline_domain<F>
domain(const bspline<F> &s) noexcept
{
  return s.ctrl.size() && s.knots.size() ? spline_domain<F>{ s.knots[s.degree], s.knots[s.ctrl.size()], true } : spline_domain<F>{};
}

template<typename S>
  requires requires(const S &s) { s.xs.size(); }
[[nodiscard, gnu::always_inline]] inline usize
knot_count(const S &s) noexcept
{
  return s.xs.size();
}

template<typename S>
  requires requires(const S &s) { s.ts.size(); }
[[nodiscard, gnu::always_inline]] inline usize
knot_count(const S &s) noexcept
{
  return s.ts.size();
}

template<typename S>
  requires requires(const S &s) { s.knots.size(); }
[[nodiscard, gnu::always_inline]] inline usize
knot_count(const S &s) noexcept
{
  return s.knots.size();
}

template<typename S>
  requires requires(const S &s) { s.ctrl.size(); }
[[nodiscard, gnu::always_inline]] inline usize
control_count(const S &s) noexcept
{
  return s.ctrl.size();
}

template<ieee754_floating F>
[[nodiscard]] inline F
evaluate(const nearest_1d<F> &s, F x, spline_cursor &cursor) noexcept
{
  const usize n = s.xs.size();
  const F *xs = s.xs.data();
  if ( n < 2 || x <= xs[0] || x >= xs[n - 1] ) return evaluate<F>(s, x);
  const usize segment = __impl_splines_bits::locate_segment<F>(xs, n, x, cursor.segment);
  const F *ys = s.ys.data();
  return (x - xs[segment] < xs[segment + 1] - x) ? ys[segment] : ys[segment + 1];
}

template<ieee754_floating F>
[[nodiscard]] inline F
evaluate(const linear_1d<F> &s, F x, spline_cursor &cursor) noexcept
{
  const usize n = s.xs.size();
  const F *xs = s.xs.data();
  if ( n < 2 || x <= xs[0] || x >= xs[n - 1] ) return evaluate<F>(s, x);
  const usize segment = __impl_splines_bits::locate_segment<F>(xs, n, x, cursor.segment);
  const F *ys = s.ys.data();
  const F fraction = (x - xs[segment]) / (xs[segment + 1] - xs[segment]);
  return math::fma<F>(fraction, ys[segment + 1] - ys[segment], ys[segment]);
}

template<ieee754_floating F>
[[nodiscard]] inline F
evaluate(const cubic_spline_1d<F> &s, F x, spline_cursor &cursor) noexcept
{
  const usize n = s.xs.size();
  const F *xs = s.xs.data();
  if ( n < 2 || x <= xs[0] || x >= xs[n - 1] ) return evaluate<F>(s, x);
  const usize segment = __impl_splines_bits::locate_segment<F>(xs, n, x, cursor.segment);
  return __impl_splines_bits::eval_cubic_local<F>(s.seg.data()[segment], x - xs[segment]);
}

template<ieee754_floating F>
[[nodiscard]] inline F
evaluate(const bspline<F> &s, F x, spline_cursor &cursor) noexcept
{
  return __impl_bspline::evaluate<F>(s, x, cursor.segment);
}

template<ieee754_floating F, usize D>
[[nodiscard]] inline vec<F, D>
evaluate(const cubic_curve_nd<F, D> &c, F t, spline_cursor &cursor) noexcept
{
  const usize n = c.ts.size();
  const F *ts = c.ts.data();
  if ( n < 2 || t <= ts[0] || t >= ts[n - 1] ) return evaluate<F, D>(c, t);
  const usize segment = __impl_splines_bits::locate_segment<F>(ts, n, t, cursor.segment);
  const F u = t - ts[segment];
  const auto &p = c.seg.data()[segment];
  vec<F, D> out{};
  __spline_arch::curve_horner(p.a.data, p.b.data, p.c.data, p.d.data, u, out.data, D);
  return out;
}

template<typename S, ieee754_floating F>
  requires requires(const S &s, F x, spline_cursor &cursor) { evaluate(s, x, cursor); }
[[nodiscard]] inline auto
evaluate_stateless(const S &s, F x) noexcept
{
  spline_cursor cursor{};
  return evaluate(s, x, cursor);
}

template<ieee754_floating F>
inline void
evaluate_sorted(const cubic_spline_1d<F> &s, const F *__restrict__ xq, F *__restrict__ out, usize count) noexcept
{
  __impl_splines_bits::__sorted_batch<false>(s, xq, out, count);
}

template<ieee754_floating F>
inline void
evaluate_sorted(const linear_1d<F> &s, const F *__restrict__ xq, F *__restrict__ out, usize count) noexcept
{
  __impl_splines_bits::__sorted_batch<false>(s, xq, out, count);
}

template<ieee754_floating F>
inline void
evaluate_sorted(const nearest_1d<F> &s, const F *__restrict__ xq, F *__restrict__ out, usize count) noexcept
{
  __impl_splines_bits::__sorted_batch<false>(s, xq, out, count);
}

template<ieee754_floating F>
inline void
evaluate_sorted(const bspline<F> &s, const F *__restrict__ xq, F *__restrict__ out, usize count) noexcept
{
  spline_cursor cursor{};
  cursor.segment = s.degree;
  __impl_bspline::evaluate_many<F>(s, xq, out, count, cursor.segment);
  if ( count ) s.last_hit = cursor.segment;
}

template<ieee754_floating F>
inline void
evaluate_streaming(const cubic_spline_1d<F> &s, const F *__restrict__ xq, F *__restrict__ out, usize count) noexcept
{
  __impl_splines_bits::__sorted_batch<true>(s, xq, out, count);
}

template<ieee754_floating F>
inline void
evaluate_streaming(const linear_1d<F> &s, const F *__restrict__ xq, F *__restrict__ out, usize count) noexcept
{
  __impl_splines_bits::__sorted_batch<true>(s, xq, out, count);
}

template<ieee754_floating F, usize D>
inline void
evaluate(const nearest_curve_nd<F, D> &s, const F *__restrict__ tq, vec<F, D> *__restrict__ out, usize count) noexcept
{
  for ( usize i = 0; i < count; ++i ) out[i] = evaluate<F, D>(s, tq[i]);
}

template<ieee754_floating F, usize D>
inline void
evaluate(const linear_curve_nd<F, D> &s, const F *__restrict__ tq, vec<F, D> *__restrict__ out, usize count) noexcept
{
  for ( usize i = 0; i < count; ++i ) out[i] = evaluate<F, D>(s, tq[i]);
}

template<ieee754_floating F, usize D>
inline void
evaluate(const cubic_curve_nd<F, D> &s, const F *__restrict__ tq, vec<F, D> *__restrict__ out, usize count) noexcept
{
  for ( usize i = 0; i < count; ++i ) out[i] = evaluate<F, D>(s, tq[i]);
}

template<ieee754_floating F, usize D>
inline void
evaluate(const regular_cubic_curve_nd<F, D> &s, const F *__restrict__ tq, vec<F, D> *__restrict__ out, usize count) noexcept
{
  for ( usize i = 0; i < count; ++i ) out[i] = evaluate<F, D>(s, tq[i]);
}

template<ieee754_floating F>
inline void
derivative(const cubic_spline_1d<F> &s, const F *__restrict__ xq, F *__restrict__ out, usize count, u32 order = 1) noexcept
{
  const usize n = s.xs.size();
  if ( count < 4 || !order || order > 3 || n < 2 || !__impl_splines_bits::is_sorted_nondecreasing(xq, count) ) {
    for ( usize i = 0; i < count; ++i ) out[i] = derivative<F>(s, xq[i], order);
    return;
  }
  const F *xs = s.xs.data();
  usize query = 0;
  while ( query < count && xq[query] <= xs[0] ) {
    out[query] = derivative<F>(s, xq[query], order);
    ++query;
  }
  while ( query < count && xq[query] < xs[n - 1] ) {
    const usize begin = query;
    usize i = __impl_splines_bits::locate_segment(xs, n, xq[query], s.last_hit);
    if ( xq[query] == xs[i + 1] ) ++i;
    const auto &p = s.seg.data()[i];
    if ( query + 1 == count || xq[query + 1] >= xs[i + 1] ) {
      const F t = xq[query] - xs[i];
      out[query] = order == 1 ? __impl_splines_bits::eval_cubic_deriv1_local(p, t)
                              : (order == 2 ? __impl_splines_bits::eval_cubic_deriv2_local(p, t) : F(6) * p[3]);
      ++query;
      continue;
    }
    query = __spline_arch::__run_end<false>(xq, count, begin, xs[i + 1]);
    // at a repeated knot the derivative uses the right segment but the cursor may still point left
    if ( xq[query - 1] > xs[i] ) s.last_hit = i;
    if ( order == 1 ) {
      for ( usize j = begin; j < query; ++j ) out[j] = __impl_splines_bits::eval_cubic_deriv1_local(p, xq[j] - xs[i]);
    } else if ( order == 2 ) {
      for ( usize j = begin; j < query; ++j ) out[j] = __impl_splines_bits::eval_cubic_deriv2_local(p, xq[j] - xs[i]);
    } else {
      for ( usize j = begin; j < query; ++j ) out[j] = F(6) * p[3];
    }
  }
  while ( query < count ) {
    out[query] = derivative<F>(s, xq[query], order);
    ++query;
  }
}

};      // namespace splines
};      // namespace math
};      // namespace micron
