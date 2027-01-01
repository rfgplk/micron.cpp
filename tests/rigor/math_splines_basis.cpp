//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/splines.hpp"
#include "../../src/std.hpp"
#include "../snowball/snowball.hpp"

namespace
{
using namespace micron;
using namespace micron::math;
using namespace micron::math::splines;

bool
near(f64 a, f64 b, f64 tolerance) noexcept
{
  return __builtin_fabs(a - b) <= tolerance * (1 + __builtin_fabs(b));
}

// start with a single active interval and apply the cox de boor recurrence by control index
template<typename F>
usize
reference(const F *knots, usize n, u32 degree, F query, f64 *values, f64 *first) noexcept
{
  const f64 x = query < knots[degree] ? knots[degree] : (query > knots[n] ? knots[n] : query);
  usize k = degree;
  if ( x > knots[degree] )
    while ( k + 1 < n && x >= knots[k + 1] ) ++k;
  values[k] = 1;
  for ( u32 p = 1; p <= degree; ++p )
    for ( usize i = k - p; i <= k; ++i ) {
      const f64 left = f64(knots[i + p]) - knots[i];
      const f64 right = f64(knots[i + p + 1]) - knots[i + 1];
      const f64 a = left ? values[i] / left : 0;
      const f64 b = right ? values[i + 1] / right : 0;
      values[i] = (x - knots[i]) * a + (knots[i + p + 1] - x) * b;
      first[i] = f64(p) * (a - b);
    }
  return k;
}

template<typename F>
bool
check_degrees()
{
  constexpr usize n = 49;
  constexpr usize count = 111;
  constexpr f64 tolerance = sizeof(F) == 4 ? 1e-5 : 2e-13;
  u64 state = 0x78a22762c90149bdULL;
  auto sample = [&] {
    state = state * 6364136223846793005ULL + 1;
    return F(state >> 40) * F(0x1p-24);
  };
  F ctrl[n], u[n + bspline_max_degree + 1], x[count], out[count];
  for ( usize i = 0; i < n; ++i ) ctrl[i] = F(2) * sample() - F(1);
  for ( u32 p = 1; p <= bspline_max_degree; ++p ) {
    for ( usize i = 0; i <= p; ++i ) u[i] = F(-3);
    for ( usize i = p + 1; i <= n; ++i ) {
      const bool repeated = p > 1 && i != p + 1 && i != n && i % 4 == 0;
      u[i] = u[i - 1] + (repeated ? F(0) : F(0.25) + sample());
    }
    for ( usize i = 1; i <= p; ++i ) u[n + i] = u[n];

    const auto s = make_bspline_from_ctrl<F>({ u, n + p + 1 }, { ctrl, n }, p);
    for ( usize i = 0; i < count; ++i ) {
      if ( i <= n )
        x[i] = u[i];
      else if ( i < n + 21 )
        x[i] = u[p] + (u[p + 1] - u[p]) * sample();
      else
        x[i] = u[p] - F(1) + (u[n] - u[p] + F(2)) * sample();
    }
    x[count - 2] = u[p] - F(2);
    x[count - 1] = u[n] + F(2);
    s.last_hit = usize(-1);
    evaluate(s, x, out, count);
    if ( s.last_hit != n - 1 ) return false;
    spline_cursor cursor{};
    cursor.segment = usize(-1);
    for ( usize i = 0; i < count; ++i ) {
      f64 values[n + 1]{}, first[n]{};
      const usize k = reference(u, n, p, x[i], values, first);
      const auto b = basis(s, x[i]);
      const auto d = basis_derivatives(s, x[i], 1);
      if ( s.last_hit != n - 1 || b.size() != n || d.size() != n * 2 ) return false;
      f64 expected = 0;
      for ( usize j = 0; j < n; ++j ) {
        expected += values[j] * ctrl[j];
        if ( !near(b[j], values[j], tolerance) || !near(d[j], values[j], tolerance) || !near(d[n + j], first[j], tolerance) ) return false;
      }
      if ( !near(out[i], expected, tolerance) || !near(evaluate(s, x[i], cursor), expected, tolerance) || cursor.segment != k )
        return false;
    }
    for ( usize i = 0; i < count; ++i ) x[i] = u[p] + (u[p + 1] - u[p]) * F(i) / F(count);
    evaluate_sorted(s, x, out, count);
    if ( s.last_hit != p ) return false;
    for ( usize i = 0; i < count; ++i )
      if ( !near(out[i], evaluate(s, x[i]), tolerance) ) return false;
  }
  return true;
}

bool
check_linear_extension()
{
  const f64 h = 10.67578125;
  const f64 u[] = { 0, 0, 0, 0, h, h, h, h }, v[] = { 0, 0, 1, 1 };
  const raw_slice<const f64> knots[] = { { u, 8 }, { v, 4 } };
  const usize shape[] = { 4, 2 };
  const u32 degree[] = { 3, 1 };
  const f64 ctrl[] = { 1, 1, 3, 3, 4, 4, 5, 5 }, weights[] = { 1, 1, 2, 2, 3, 3, 4, 4 };
  auto s = make_tensor_nurbs<f64, f64, 2>(knots, shape, degree, { ctrl, 8 }, { weights, 8 });
  s.mode[0] = extension_mode::linear;
  const f64 x[] = { -h / 3, 0 };
  const f64 value = evaluate(s, x), slope = partial_derivative(s, x, usize(0));
  invalidate_basis_cache(s);
  return near(value, -4, 1e-14) && slope == 0 && value == evaluate(s, x) && slope == partial_derivative(s, x, usize(0));
}

bool
check_zero_span()
{
  const f64 u[] = { 0, 0, 0, 0, 0, 1, 1, 1, 1, 1 };
  const f64 ctrl[] = { 2, 1, 4, 3, 5, 6 };
  const auto s = make_bspline_from_ctrl<f64>({ u, 10 }, { ctrl, 6 }, 3);
  const f64 x[] = { -1, 0, 0.125, 0.5, 0.75, 1, 2 };
  f64 out[7];
  evaluate_sorted(s, x, out, 7);
  if ( out[0] != ctrl[0] || out[1] != ctrl[0] || out[5] != ctrl[4] || out[6] != ctrl[4] || s.last_hit != 5 ) return false;
  const auto b = basis(s, f64(0));
  for ( f64 v : b )
    if ( v != 0 ) return false;
  return true;
}

template<usize P>
bool
check_tensor(bool mixed)
{
  const f64 cubic[] = { 0, 0, 0, 0, 0.25, 0.25, 1, 1, 1, 1 };
  const f64 quadratic[] = { 0, 0, 0, 0.125, 0.625, 0.875, 1, 1, 1 };
  raw_slice<const f64> knots[P];
  usize shape[P], total = 1;
  u32 degree[P];
  f64 coords[P], b[P][7]{}, d[P][6]{};
  for ( usize axis = 0; axis < P; ++axis ) {
    degree[axis] = mixed && axis == 1 ? 2 : 3;
    knots[axis] = degree[axis] == 3 ? raw_slice<const f64>{ cubic, 10 } : raw_slice<const f64>{ quadratic, 9 };
    shape[axis] = 6;
    total *= shape[axis];
    coords[axis] = f64(axis + 2) / 8;
    reference(knots[axis].ptr, shape[axis], degree[axis], coords[axis], b[axis], d[axis]);
  }
  f64 ctrl[1296], weights[1296], expected = 0, numerator = 0, denominator = 0, derivatives[P]{};
  for ( usize i = 0; i < total; ++i ) {
    ctrl[i] = f64(i * 19 % 37) - 17;
    weights[i] = f64(1 + i % 13) / 8;
    usize index[P], offset = i;
    for ( usize axis = P; axis-- > 0; ) {
      index[axis] = offset % shape[axis];
      offset /= shape[axis];
    }
    f64 w = 1;
    for ( usize axis = 0; axis < P; ++axis ) w *= b[axis][index[axis]];
    expected += w * ctrl[i];
    numerator += w * weights[i] * ctrl[i];
    denominator += w * weights[i];
    for ( usize j = 0; j < P; ++j ) {
      f64 term = ctrl[i];
      for ( usize axis = 0; axis < P; ++axis ) term *= axis == j ? d[axis][index[axis]] : b[axis][index[axis]];
      derivatives[j] += term;
    }
  }
  auto s = make_tensor_bspline<f64, f64, P>(knots, shape, degree, { ctrl, total });
  auto r = make_tensor_nurbs<f64, f64, P>(knots, shape, degree, { ctrl, total }, { weights, total });
  for ( usize pass = 0; pass < 3; ++pass ) {
    if ( pass == 1 ) {
      invalidate_basis_cache(s);
      invalidate_basis_cache(r);
    }
    if ( pass == 2 ) {
      rebuild_basis_cache(s);
      rebuild_basis_cache(r);
    }
    if ( !near(evaluate(s, coords), expected, 3e-13) || !near(evaluate(r, coords), numerator / denominator, 3e-13) ) return false;
    const auto g = gradient(s, coords);
    for ( usize axis = 0; axis < P; ++axis )
      if ( !near(g[axis], derivatives[axis], 2e-12) ) return false;
  }
  return true;
}
}      // namespace

int
main()
{
  sb::test_case("basis rows and de boor evaluation across all degrees and repeated knots");
  sb::require_true(check_degrees<f32>());
  sb::require_true(check_degrees<f64>());
  sb::require_true(check_zero_span());
  sb::end_test_case();

  sb::test_case("cubic and mixed tensor products with cached and uncached basis rows");
  sb::require_true(check_tensor<2>(false) && check_tensor<2>(true));
  sb::require_true(check_tensor<3>(false) && check_tensor<3>(true));
  sb::require_true(check_tensor<4>(false) && check_tensor<4>(true));
  sb::require_true(check_linear_extension());
  sb::end_test_case();
  return 1;
}
