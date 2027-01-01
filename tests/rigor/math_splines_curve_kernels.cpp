//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/splines.hpp"
#include "../../src/std.hpp"
#include "../snowball/snowball.hpp"

using namespace micron;
using namespace micron::math;
using namespace micron::math::splines;
using sb::require_true;

static bool
near(f64 actual, f64 expected, f64 tol = 2e-11)
{
  return math::fabs(actual - expected) <= tol * (f64(1) + math::fabs(expected));
}

template<typename F, usize D>
static void
check_bezier()
{
  constexpr usize max = bspline_max_degree + 1;
  constexpr f64 tol = sizeof(F) == 4 ? f64(2e-5) : f64(5e-12);
  vec<F, D> points[max];
  F weights[max];
  u64 state = 0xfa0127b378a4d39cULL;
  auto random = [&] {
    state = state * 6364136223846793005ULL + 1442695040888963407ULL;
    return F(state >> 40) * F(0x1p-24);
  };
  for ( usize i = 0; i < max; ++i ) {
    weights[i] = random() + F(0.5);
    for ( usize d = 0; d < D; ++d ) points[i][d] = random() * F(2) - F(1);
  }
  for ( usize n = 2; n <= max; ++n ) {
    const auto polynomial = make_bezier_curve<F, D>(points, n);
    const auto rational = make_rational_bezier_curve<F, D>(points, { weights, n }, n);
    for ( usize j = 0; j <= 32; ++j ) {
      const F t = F(j) / F(32);
      const auto a = evaluate(polynomial, t);
      const auto b = evaluate(rational, t);
      // form the bernstein basis independently of de casteljau
      f64 basis[max]{ f64(1) };
      for ( usize k = 1; k < n; ++k ) {
        for ( usize i = k; i; --i ) basis[i] = (f64(1) - t) * basis[i] + t * basis[i - 1];
        basis[0] *= f64(1) - t;
      }
      for ( usize d = 0; d < D; ++d ) {
        f64 sum = 0, numerator = 0, denominator = 0;
        for ( usize i = 0; i < n; ++i ) {
          sum += basis[i] * points[i][d];
          numerator += basis[i] * weights[i] * points[i][d];
          denominator += basis[i] * weights[i];
        }
        require_true(near(a[d], sum, tol) && near(b[d], numerator / denominator, tol));
      }
    }
  }
}

int
main()
{
  sb::test_case("bezier coordinates and weights across all degrees and packet tails");
  check_bezier<f32, 3>();
  check_bezier<f32, 9>();
  check_bezier<f64, 4>();
  check_bezier<f64, 6>();
  sb::end_test_case();

  sb::test_case("zero homogeneous denominators during polynomial continuation");
  {
    const f64 knots[] = { 0, 0, 1, 1 }, weights[] = { 1, 2 };
    const vec<f64, 2> pts[] = { { 1, 2 }, { 3, 5 } };
    auto b = make_rational_bezier_curve<f64, 2>(pts, { weights, 2 }, 2);
    auto r = make_nurbs_curve<f64, 2>({ knots, 4 }, pts, { weights, 2 }, 2, 1);
    b.mode = r.mode = extension_mode::polynomial;
    const vec<f64, 2> expected{ -4, -6 };
    require_true(evaluate(b, f64(-1)) == expected && evaluate(r, f64(-1)) == expected);
    require_true(derivative(r, f64(-1)) == vec<f64, 2>{});
  }
  sb::end_test_case();

  sb::test_case("rational derivatives of one divided by one plus t");
  {
    for ( u32 degree : { 1u, 2u, 3u, 4u, 8u } ) {
      const usize n = degree + 1;
      const auto knots = make_uniform_clamped_knots<f64>(n, degree, 0, 1);
      vec<f64, 2> points[9];
      f64 weights[9];
      for ( usize i = 0; i < n; ++i ) {
        weights[i] = f64(1) + f64(i) / f64(degree);
        points[i] = { f64(1) / weights[i], (weights[i] - f64(1)) / weights[i] };
      }
      auto r = make_nurbs_curve<f64, 2>({ knots.data(), knots.size() }, points, { weights, n }, n, degree);
      for ( usize pass = 0; pass < 2; ++pass ) {
        f64 expected = f64(1) / f64(1.5);
        for ( u32 k = 1; k <= degree; ++k ) {
          expected *= -f64(k) / f64(1.5);
          const auto value = derivative(r, f64(0.5), k);
          require_true(near(value[0], expected, 1e-8) && near(value[1], -expected, 1e-8));
        }
        require_true(derivative(r, f64(0.5), degree + 1) == vec<f64, 2>{});
        invalidate_basis_cache(r);
      }
    }
  }
  sb::end_test_case();

  sb::test_case("repeated knots preserve the external cursor and derivative side");
  {
    const f64 knots[] = { 0, 0, 0, 0, 0.375, 0.375, 0.375, 1, 1, 1, 1 };
    const f64 weights[] = { 1, 2, 3, 1, 2, 1, 2 };
    const vec<f64, 2> points[] = { { 1, 1 }, { 3, -1 }, { 3, 0 }, { 2, 1 }, { 2, 4 }, { 0, 2 }, { -1, 3 } };
    auto r = make_nurbs_curve<f64, 2>({ knots, 11 }, points, { weights, 7 }, 7, 3);
    r.last_hit = 3;
    spline_cursor cursor{ ~usize(0) };
    require_true(evaluate(r, f64(0.375), cursor) == points[3]);
    require_true(cursor.segment == 6 && r.last_hit == 3);
    for ( usize pass = 0; pass < 2; ++pass ) {
      const auto slope = derivative(r, f64(0.375));
      require_true(near(slope[0], 0) && near(slope[1], 28.8));
      invalidate_basis_cache(r);
    }
  }
  sb::end_test_case();

  sb::test_case("weighted least squares recovers a quadratic across repeated knots");
  {
    constexpr usize n = 25;
    const f64 knots[] = { 0, 0, 0, 0, 0.25, 0.5, 0.5, 1, 1, 1, 1 };
    f64 ts[n], weights[n];
    vec<f64, 2> points[n];
    for ( usize i = 0; i < n; ++i ) {
      ts[i] = f64(i) / f64(n - 1);
      weights[i] = f64(0.75) + f64(0.125) * f64(i % 5);
      points[i] = { ts[i], ts[i] * ts[i] };
    }
    for ( auto method : { lsq_method::householder_qr, lsq_method::normal_equations } ) {
      build_info<f64> info{};
      const auto curve = make_lsq_bspline_curve<f64, 2>({ ts, n }, points, n, { knots, 11 }, 3, { weights, n }, method, &info);
      require_true(info.status == build_status::ok);
      for ( usize i = 0; i < n; ++i ) {
        const auto value = evaluate(curve, ts[i]);
        require_true(near(value[0], points[i][0]) && near(value[1], points[i][1]));
      }
    }
  }
  sb::end_test_case();

  sb::test_case("shared cubic solve across short and nonuniform knot sets");
  {
    const f64 ts[] = { 0, 0.125, 0.25, 0.5625, 0.875, 1 };
    vec<f64, 3> points[6];
    for ( usize i = 0; i < 6; ++i ) points[i] = { ts[i], ts[i] * ts[i], ts[i] * ts[i] * ts[i] };
    for ( usize n = 2; n <= 6; ++n ) {
      const f64 end = ts[n - 1];
      const vec<f64, 3> left{ 1, 0, 0 }, right{ 1, 2 * end, 3 * end * end };
      for ( auto bc : { bc_kind::natural, bc_kind::clamped, bc_kind::not_a_knot } ) {
        auto curve = make_cubic_curve<f64, 3>({ ts, n }, points, n, bc, left, right);
        const auto packed = pack(curve);
        for ( usize d = 0; d < 3; ++d ) {
          f64 axis[6];
          for ( usize i = 0; i < n; ++i ) axis[i] = points[i][d];
          const auto scalar = make_cubic<f64>({ ts, n }, { axis, n }, bc, left[d], right[d]);
          for ( usize i = 0; i <= 32; ++i ) {
            const f64 t = end * f64(i) / f64(32);
            require_true(near(evaluate(curve, t)[d], evaluate(scalar, t)));
            require_true(near(evaluate(packed, t)[d], evaluate(scalar, t)));
          }
        }
      }
    }
    const auto curve = make_cubic_curve<f64, 3>({ ts, 6 }, points, 6, bc_kind::not_a_knot);
    for ( f64 t : { f64(0), f64(0.25), f64(0.75), f64(1) } ) {
      const f64 norm = 1 + 4 * t * t + 9 * t * t * t * t;
      const f64 cross = 4 + 36 * t * t + 36 * t * t * t * t;
      require_true(near(curvature(curve, t), math::fsqrt(cross / norm) / norm));
      require_true(near(torsion(curve, t), f64(12) / cross));
    }
    require_true(curvature(curve, f64(-1)) == 0 && torsion(curve, f64(2)) == 0);
  }
  sb::end_test_case();

  sb::test_case("arc sampling at rest and along a nonuniform straight path");
  {
    const f64 ts[] = { 0, 0.25, 0.5, 1 };
    vec<f64, 2> points[4]{};
    const auto still = make_cubic_curve<f64, 2>({ ts, 4 }, points, 4);
    for ( auto p : sample_uniform_arc_length(still, 11, 3) ) require_true(p == points[0]);
    for ( usize i = 0; i < 4; ++i ) points[i][0] = ts[i] * ts[i];
    const auto line = make_cubic_curve<f64, 2>({ ts, 4 }, points, 4, bc_kind::clamped, {}, { 2, 0 });
    require_true(sample_uniform_arc_length(line, 0).size() == 0);
    require_true(sample_uniform_arc_length(line, 1)[0] == points[0]);
    const auto samples = sample_uniform_arc_length(line, 73, 32);
    for ( usize i = 0; i < samples.size(); ++i ) {
      require_true(near(samples[i][0], f64(i) / f64(72)));
      require_true(samples[i][1] == 0);
    }
    require_true(near(arc_length(line, f64(1), f64(0), 17), -1));
  }
  sb::end_test_case();
  return 1;
}
