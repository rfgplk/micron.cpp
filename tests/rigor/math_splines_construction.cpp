//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/splines.hpp"
#include "../snowball/snowball.hpp"

namespace
{
using namespace micron;
using namespace micron::math;
using namespace micron::math::splines;
using sb::require_true;

constexpr usize count = 47;

template<typename F>
bool
near(f64 a, f64 b)
{
  constexpr f64 tolerance = sizeof(F) == 4 ? 2e-5 : 8e-14;
  return __builtin_fabs(a - b) <= tolerance * (1 + __builtin_fabs(b));
}

template<typename F>
void
check_cubic(const F *x, const F *y, usize n, bc_kind bc)
{
  build_info<F> info{};
  const auto s = make_cubic<F>({ x, n }, { y, n }, bc, F(-1.25), F(0.75), &info);
  require_true(info.status == build_status::ok && s.bc == bc && s.xs.size() == n && s.seg.size() == n - 1);
  // interpolation and continuity together with the two boundary equations determine the cubic
  for ( usize i = 0; i + 1 < n; ++i ) {
    const auto &p = s.seg[i];
    const f64 h = x[i + 1] - x[i];
    const f64 right = p[0] + h * p[1] + h * h * p[2] + h * h * h * p[3];
    const f64 slope = p[1] + 2 * h * p[2] + 3 * h * h * p[3];
    const f64 curvature = 2 * p[2] + 6 * h * p[3];
    require_true(s.xs[i] == x[i] && s.xs[i + 1] == x[i + 1] && p[0] == y[i] && near<F>(right, y[i + 1]));
    if ( i + 2 < n ) {
      require_true(near<F>(slope, s.seg[i + 1][1]) && near<F>(curvature, 2 * s.seg[i + 1][2]));
    } else if ( bc == bc_kind::clamped ) {
      require_true(near<F>(s.seg[0][1], -1.25) && near<F>(slope, 0.75));
    } else if ( bc == bc_kind::natural || n == 2 ) {
      require_true(near<F>(s.seg[0][2], 0) && near<F>(curvature, 0));
    } else if ( n == 3 ) {
      require_true(near<F>(s.seg[0][3], 0) && near<F>(p[3], 0));
    } else {
      require_true(near<F>(s.seg[0][3], s.seg[1][3]) && near<F>(p[3], s.seg[i - 1][3]));
    }
  }
}

f64
endpoint(f64 h, f64 next_h, f64 d, f64 next_d)
{
  const f64 slope = d + (d - next_d) * h / (h + next_h);
  if ( slope * d <= 0 ) return 0;
  return __builtin_fabs(slope) > 3 * __builtin_fabs(d) ? 3 * d : slope;
}

template<typename F>
void
check_slopes(const F *x, const F *y, usize n)
{
  const auto p = make_pchip<F>({ x, n }, { y, n });
  const auto s = make_steffen<F>({ x, n }, { y, n });
  require_true(p.seg.size() == n - 1 && s.seg.size() == n - 1);
  f64 h[count], d[count];
  for ( usize i = 0; i + 1 < n; ++i ) {
    h[i] = f64(x[i + 1]) - x[i];
    d[i] = (f64(y[i + 1]) - y[i]) / h[i];
  }
  for ( usize i = 0; i < n; ++i ) {
    f64 pchip = 0, steffen = 0;
    if ( n == 2 )
      pchip = steffen = d[0];
    else if ( !i )
      pchip = steffen = endpoint(h[0], h[1], d[0], d[1]);
    else if ( i == n - 1 )
      pchip = steffen = endpoint(h[i - 1], h[i - 2], d[i - 1], d[i - 2]);
    else if ( d[i - 1] * d[i] > 0 ) {
      const f64 a = d[i - 1], b = d[i], t = h[i - 1] / (h[i - 1] + h[i]);
      pchip = 3 * a * b / ((2 - t) * b + (1 + t) * a);
      steffen = a + t * (b - a);
      if ( __builtin_fabs(steffen) > 2 * __builtin_fabs(a) ) steffen = 2 * a;
      if ( __builtin_fabs(steffen) > 2 * __builtin_fabs(b) ) steffen = 2 * b;
    }
    require_true(near<F>(derivative(p, x[i]), pchip) && near<F>(derivative(s, x[i]), steffen));
    require_true(near<F>(evaluate(p, x[i]), y[i]) && near<F>(evaluate(s, x[i]), y[i]));
  }
}

template<typename F>
void
check_smoothing(const F *x, const F *y, const F *w, usize n, F lambda)
{
  build_info<F> info{};
  const auto s = make_smoothing<F>({ x, n }, { y, n }, { w, w ? n : 0 }, lambda, &info);
  require_true(info.status == build_status::ok && s.seg.size() == n - 1 && s.bc == bc_kind::natural);
  f64 rss = 0;
  for ( usize i = 0; i < n; ++i ) {
    // at a minimizer the jump in the third derivative balances the weighted residual
    const f64 left = i ? 6 * s.seg[i - 1][3] : 0;
    const f64 right = i + 1 < n ? 6 * s.seg[i][3] : 0;
    const f64 residual = f64(y[i]) - evaluate(s, x[i]);
    require_true(near<F>((w ? w[i] : 1) * residual, lambda * (right - left)));
    rss += residual * residual;
  }
  require_true(near<F>(rss, info.residual));
}

template<typename F>
void
check_adaptive(const F *x, const F *y, usize n, F tolerance, usize budget)
{
  build_info<F> info{};
  const auto s = make_adaptive_knots<F>({ x, n }, { y, n }, tolerance, budget, &info);
  bool active[count]{};
  active[0] = active[n / 3] = active[2 * n / 3] = active[n - 1] = true;
  F kx[count], ky[count];
  for ( usize iter = 1;; ++iter ) {
    usize m = 0;
    for ( usize i = 0; i < n; ++i )
      if ( active[i] ) {
        kx[m] = x[i];
        ky[m++] = y[i];
      }
    const auto ref = make_cubic<F>({ kx, m }, { ky, m });
    F worst = 0;
    usize pos = 0;
    for ( usize i = 0; i < n; ++i ) {
      if ( active[i] ) continue;
      const F error = math::fabs(y[i] - evaluate(ref, x[i]));
      if ( error > worst ) {
        worst = error;
        pos = i;
      }
    }
    if ( worst <= tolerance || m == budget ) {
      require_true(info.status == (worst <= tolerance ? build_status::ok : build_status::max_iter));
      require_true(info.n_iterations == iter && near<F>(info.residual, worst));
      require_true(s.last_hit == ref.last_hit && s.xs.size() == ref.xs.size() && s.seg.size() == ref.seg.size());
      for ( usize i = 0; i < s.xs.size(); ++i ) require_true(s.xs[i] == ref.xs[i]);
      return;
    }
    active[pos] = true;
  }
}

template<typename F>
void
check_builders()
{
  u64 state = 0x5b25fa3467bcd862ULL;
  auto sample = [&] {
    state = state * 6364136223846793005ULL + 1;
    return F(state >> 40) * F(0x1p-24);
  };
  F x[count], y[count], w[count];
  for ( usize i = 0; i < count; ++i ) {
    x[i] = (i ? x[i - 1] : F(-17)) + F(0.5) + sample();
    y[i] = i % 7 == 4 ? y[i - 1] : F(2) * sample() - F(1);
    w[i] = F(0.5) + sample();
  }
  sb::test_case("nonuniform cubic boundary equations and shape preserving slopes");
  for ( usize n = 2; n <= count; ++n ) {
    for ( auto bc : { bc_kind::natural, bc_kind::clamped, bc_kind::not_a_knot } ) check_cubic(x, y, n, bc);
    check_slopes(x, y, n);
  }
  sb::end_test_case();
  sb::test_case("weighted and uniform smoothing satisfy the variational equations");
  for ( usize n = 4; n <= count; ++n ) {
    check_smoothing<F>(x, y, nullptr, n, F(0.125));
    check_smoothing(x, y, w, n, F(0.25));
  }
  sb::end_test_case();
  sb::test_case("adaptive knots match the scalar greedy scan including ties and empty fits");
  for ( usize n = 4; n <= count; ++n ) check_adaptive(x, y, n, F(0.125), 12);
  check_adaptive(x, y, count, F(0.01), count + 1);
  F tx[]{ 0, 1, 2, 3, 4, 5, 6 }, ty[]{ 0, 1, 0, -1, 0, 1, 0 };
  check_adaptive(tx, ty, 7, F(0.5), 5);
  tx[1] = F(1e-15);
  tx[2] = F(2e-15);
  check_adaptive(tx, ty, 7, F(0.5), 5);
  sb::end_test_case();

  sb::test_case("invalid inputs and failed pivots leave no partial segments");
  build_info<F> info{};
  auto failed
      = [&](const cubic_spline_1d<F> &s, build_status expected) { require_true(info.status == expected && s.xs.empty() && s.seg.empty()); };
  failed(make_cubic<F>({ tx, 7 }, { ty, 7 }, bc_kind::not_a_knot, 0, 0, &info), build_status::degenerate);
  failed(make_cubic<F>({ tx, 3 }, { ty, 3 }, bc_kind::clamped, 0, 0, &info), build_status::singular_system);
  failed(make_steffen<F>({ x, 1 }, { y, 1 }, &info), build_status::too_few_points);
  failed(make_smoothing<F>({ x, 7 }, { y, 7 }, { w, 6 }, F(1), &info), build_status::size_mismatch);
  failed(make_adaptive_knots<F>({ x, 7 }, { y, 7 }, F(0.5), 3, &info), build_status::invalid_argument);
  tx[2] = tx[1];
  failed(make_pchip<F>({ tx, 7 }, { ty, 7 }, &info), build_status::non_monotonic_x);
  failed(make_adaptive_knots<F>({ tx, 7 }, { ty, 7 }, F(0.5), 5, &info), build_status::non_monotonic_x);
  sb::end_test_case();
}
}      // namespace

int
main()
{
  check_builders<f32>();
  check_builders<f64>();
  return 1;
}
