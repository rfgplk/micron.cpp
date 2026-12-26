//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

// No FreeBSD harness here. The same test runs under the wasm32 Node host.
#include "../../src/array/array.hpp"
#include "../../src/math/activation.hpp"
#include "../../src/math/blas/level1.hpp"
#include "../../src/math/branchless.hpp"
#include "../../src/math/decimal.hpp"
#include "../../src/math/geometry.hpp"
#include "../../src/math/integrate/newton_cotes.hpp"
#include "../../src/math/integrate/richardson.hpp"
#include "../../src/math/integrate/romberg.hpp"
#include "../../src/math/linalg/poly.hpp"
#include "../../src/math/numeric.hpp"
#include "../../src/math/quaternions/batched.hpp"
#include "../../src/math/splines/batch.hpp"
#include "../../src/math/splines/piecewise_1d.hpp"
#include "../../src/math/student.hpp"
#include "../../src/math/symbolic.hpp"

namespace
{
using namespace micron::math;
namespace st = micron::math::statistics;
namespace dec = micron::math::linalg::decomp;

bool
near(f64 x, f64 y)
{
  return mk::manip::fabs(x - y) < 1e-10;
}

bool
systems()
{
  auto a = dynmat<f64>::with_ld(3, 3, 5);
  auto b = dynmat<f64>::with_ld(3, 4, 6);
  u32 state = 0x239ca8b1;
  for ( int trial = 0; trial < 24; ++trial ) {
    for ( usize i = 0; i < a.size(); ++i ) a[i] = ieee::qnan_v<f64>();
    for ( usize i = 0; i < b.size(); ++i ) b[i] = ieee::qnan_v<f64>();
    for ( usize i = 0; i < 3; ++i ) {
      for ( usize k = 0; k < 3; ++k ) {
        state = 1664525u * state + 1013904223u;
        a.at(i, k) = f64(state >> 28) - 8 + (k == (i + 1) % 3 ? 32 : 0);
      }
      for ( usize j = 0; j < 4; ++j ) {
        f64 sum = 0;
        for ( usize k = 0; k < 3; ++k ) sum += a.at(i, k) * (f64(k) - j);
        b.at(i, j) = sum;
      }
    }
    for ( unsigned method = 0; method <= unsigned(dec::solve_method::minimum_norm); ++method ) {
      const auto solution = dec::solve(a, b, dec::solve_method(method));
      if ( solution.status != dec::solve_status::ok || solution.rank != 3 || solution.x.size() != 12 ) return false;
      for ( usize k = 0; k < 3; ++k )
        for ( usize j = 0; j < 4; ++j )
          if ( !near(solution.x.at(k, j), f64(k) - j) ) return false;
    }
  }
  const auto rank = dec::solve(a, dynmat<f64>(3, 0), dec::solve_method::minimum_norm);
  if ( rank.rank != 3 || !rank.x.empty() ) return false;
  b.ld = ~usize(0);
  if ( dec::solve(a, b, dec::solve_method::column_qr).status != dec::solve_status::bad_shape ) return false;
  a.ld = 1;
  if ( !dec::lu_pivot(a).singular || !dec::lu_pivot_full(a).singular || !ieee::is_nan(dec::rcond(a)) ) return false;
  dynvec<f64> x(4), y(4);
  for ( usize i = 0; i < 4; ++i ) {
    x[i] = f64(i);
    y[i] = 2 * x[i] + 3;
  }
  const auto fit = linalg::poly::polyfit(x, y, 1);
  return fit.size() == 2 && near(fit[0], 2) && near(fit[1], 3);
}

bool
samples()
{
  micron::array<f64, 3> x{ 1, 2, 3 };
  micron::vector<f64> y{ 2, 4, 6 };
  micron::array<u64, 4> bins{};
  micron::array<st::frequency_edge<f64>, 3> edges{};
  if ( !st::frequency(y, x, bins, edges) || bins[1] != 1 || bins[3] != 2 ) return false;
  const micron::array<f64, 3> shuffled{ 3, 1, 2 };
  const micron::array<f64, 7> values{ 0, 1, 2, 3, 4, 5, 6 };
  if ( !st::frequency(values, shuffled, bins, edges) || bins[0] != 1 || bins[1] != 2 || bins[2] != 1 || bins[3] != 3 ) return false;
  if ( !near(st::binomial_interval(4, .5, 1, 3), .875) || !near(st::hypergeometric_cumulative(1, 2, 2, 4), 5. / 6)
       || !near(st::negative_binomial_cumulative(1, 2, .5), .5) )
    return false;
  if ( !near(st::f_test(x, y), .4) || !near(st::student_test(x, y, 2, st::student_samples::paired), 1 - micron::math::fsqrt(6. / 7)) )
    return false;
  if ( !near(st::student_quantile(.975, 30), 2.042272456301238) || !near(st::f_inverse_survival(.05, 5, 10), 3.325834530413) ) return false;
  if ( !near(st::central_moments(x).variance(true), 1) || st::trimmed_mean(y, 1) != 4 ) return false;
  const f64 tiny[]{ 0, 0x1p-1000 }, zero[]{ 0, 0 }, large[]{ 0, 0x1p600 }, one[]{ 0, 1 };
  if ( !near(st::student_test({ tiny, 2 }, { zero, 2 }, 2, st::student_samples::unequal_variance), .5) ) return false;
  if ( !near(st::f_test({ one, 2 }, { large, 2 }) * 0x1p600, 1.2732395447351627) ) return false;
  // The host may flush subnormals on comparison once the function returns.
  const u64 tail = ieee::to_bits(st::student_two_tailed(1e155, 2));
  const u64 expected = ieee::to_bits(f64(1e-310));
  if ( !(st::student_two_tailed(1e160, 1.5) > 0) || tail < expected - 1 || tail > expected + 1 ) return false;
  f64 storage[]{ 1, 2, 3, 4, 9 };
  micron::raw_slice<f64> input{ storage, 3 }, output{ storage + 1, 3 };
  if ( !st::standardize(input, output, 1, .5) || storage[1] != 0 || storage[2] != 2 || storage[3] != 4 || storage[4] != 9 ) return false;
  return !st::central_moments(storage + 3, storage).count && ieee::is_nan(st::trimmed_mean(storage + 1, storage, .1));
}

bool
numbers()
{
  for ( u32 i = 0; i < 4096; ++i ) {
    if ( fsqrt(float(i * i)) != i || fsqrt(double(i * i)) != i ) return false;
  }
  const f32 small32 = 0x1.8p-24f;
  const f64 small64 = 0x1.8p-53;
  if ( u64(ieee::ulp_distance<f32>(mk::log_ns::log1p(small32), small32 - small32 * small32 * .5f)) > 2
       || u64(ieee::ulp_distance<f64>(mk::log_ns::log1p(small64), small64 - small64 * small64 * .5)) > 2 )
    return false;
  micron::array<char, 32> output{};
  micron::array<char, 2> short_buffer{ 'a', 'b' };
  if ( binary64_to_shortest(short_buffer, .1) || short_buffer[0] != 'a' || short_buffer[1] != 'b' ) return false;
  if ( binary64_to_shortest(output, .1).size != 3 || output[2] != '1' ) return false;
  if ( binary64_to_scientific(output, -1.25, { 1 }).size != 8 || output[3] != '2' ) return false;
  if ( integer_to_scientific(output, 9995).size != 8 || output[7] != '4' ) return false;
  micron::array<u64, 3> groups{ 2, 3, 4 };
  if ( permutations_with_repetition(3, 7) != 2187 || ieee::is_finite(permutations_with_repetition(2, 1024)) ) return false;
  if ( multinomial(groups) != 1260 || bounded_comb(67, 33, ~u64(0)).value != 14226520737620288370ull ) return false;
  if ( branchless::abs64(i64(u64(1) << 63)) != i64(u64(1) << 63) || !(activation::gelu(-10.) < 0) ) return false;
  if ( activation::gelu(-ieee::inf_v<f64>()) != 0 || !(activation::gelu_approx(-6.) < 0) ) return false;
  f64 d1 = 1, d2 = -1, x1 = 0, param[5]{};
  blas::level1::rotmg<f64>(d1, d2, x1, 0x1p-600, param);
  if ( !ieee::is_nan(param[0]) ) return false;
  blas::level1::rotm<f64>(1, &d1, 1, &d2, 1, param);
  if ( d1 != 1 || d2 != -1 ) return false;
  f64 c, s, a = 0x1p1000, b = 0x1p1000;
  blas::level1::rotg(a, b, c, s);
  if ( !near(c * c + s * s, 1) ) return false;
  const f64 endpoints[]{ -0x1p100, 1 }, values[]{ 0x1p100, 0 };
  if ( interp<f64>(0., endpoints, values, 2) != 1 ) return false;
  micron::vector<f64> in{ 1, 2, 3 }, short_out{ 17 };
  gradient(in, short_out);
  convolve(in, in, short_out);
  correlate(in, in, short_out);
  if ( short_out[0] != 17 || !ieee::is_nan(interp(1., in, short_out)) ) return false;
  micron::array<f64, 3> samples{ 3, 5, 7 }, slopes{};
  gradient(in, samples, slopes);
  if ( slopes[0] != 2 || slopes[1] != 2 || slopes[2] != 2 ) return false;
  micron::array<u64, 2> buckets{};
  histogram(in, 0., 4., buckets);
  if ( buckets[0] != 1 || buckets[1] != 2 ) return false;
  bincount(groups, buckets);
  if ( buckets[0] || buckets[1] ) return false;
  u64 counts[2]{};
  const u64 ids[]{ 0, 1, 0x100000000ull };
  bincount(ids, 3, counts, 2);
  if ( counts[0] != 1 || counts[1] != 1 ) return false;
  const f64 small[]{ 0, ieee::from_bits<f64>(1), ieee::from_bits<f64>(2) };
  histogram<f64>(small, 3, 0, small[2], counts, 2);
  return counts[0] == 1 && counts[1] == 1;
}

bool
curves()
{
  const f64 x[]{ 0, 1 }, y[]{ 0, 1 };
  const auto cubic = splines::make_cubic<f64>({ x, 2 }, { y, 2 }, splines::bc_kind::clamped, 0, 3);
  if ( !near(splines::integral<f64>(cubic, 0., 1.), .25) || !near(splines::derivative<f64>(cubic, 1., 3), 6) ) return false;
  const auto nearest = splines::make_nearest<f64>({ x, 2 }, { y, 2 });
  const auto step = splines::make_constant<f64>({ x, 2 }, { y, 2 });
  f64 query[]{ .25, .5, .75 }, out[3]{};
  splines::evaluate_sorted(nearest, query, out, 3);
  if ( out[0] || out[1] != 1 || out[2] != 1 || splines::evaluate<f64>(step, .5) != 1 ) return false;
  bool converged = false;
  const auto square = [](f64 t) { return t * t; };
  if ( !near(integrate::romberg(square, 0., 1., 1e-12, 8, converged), 1. / 3) || !converged ) return false;
  if ( !near(integrate::richardson::extrapolate(square, 1., 2., 2, 8, 1e-12, nullptr, converged), 0) || !converged ) return false;
  return near(integrate::newton_cotes<8>(square, 0., 1.), 1. / 3) && near(integrate::newton_cotes_open<8>(square, 0., 1.), 1. / 3);
}

bool
directions()
{
  constexpr f64 peak = 0x1.fffffffffffffp1023;
  using v = vec<f64, 3>;
  const geometry::parametrized_line<f64, 3> line{ v{ -peak, 0, 0 }, v{ 1, 0, 0 } };
  if ( !near(line.distance(v{ peak, 3, 4 }), 5) ) return false;
  const auto plane = geometry::hyperplane<f64, 3>::through3(v{}, v{ peak, 0, 0 }, v{ 0, peak, 0 });
  if ( !line.parallel(plane) || plane.normal.data[2] != 1 ) return false;
  const auto projection = geometry::perspective_projection(f64(1), f64(1), f64(2), ieee::inf_v<f64>());
  if ( projection.M.data[10] != -1 || projection.M.data[11] != -4 ) return false;
  geometry::aligned_box<f64, 2> box{ { -peak, 0 }, { peak, .25 } };
  if ( box.volume() != peak * .5 ) return false;
  using v3f = vec<f32, 3>;
  const auto camera = geometry::look_at(v3f{}, v3f{ 0, 0, -0x1p100f }, v3f{ 0, 0x1p-100f, 0 });
  if ( camera.M.data[0] != 1 || camera.M.data[5] != 1 || camera.M.data[10] != 1 ) return false;
  const auto tiny = quaternions::to_axis_angle(quaternions::quaternion<f64>{ 0, 0x1p-600, 0, 1 });
  if ( tiny.axis.y != 1 || !near(tiny.angle * 0x1p599, 1) ) return false;
  for ( usize k = 0; k < 9; ++k ) {
    quaternions::quaternion<f64> q[9];
    quaternions::quaternion<f32> single[9];
    for ( auto &item : q ) item = { 0, 3, 4, 0 };
    for ( auto &item : single ) item = { 0, 3, 4, 0 };
    q[k] = { 0, 3e200, 4e200, 0 };
    single[k] = { 0, 3e30f, 4e30f, 0 };
    quaternions::batched_normalize(q, q, 9);
    quaternions::batched_normalize(single, single, 9);
    for ( const auto &item : q )
      if ( !near(item.y, .6) || !near(item.z, .8) ) return false;
    for ( const auto &item : single )
      if ( !(mk::manip::fabs(item.y - .6f) < 1e-5 && mk::manip::fabs(item.z - .8f) < 1e-5) ) return false;
  }
  return true;
}

bool
expressions()
{
  namespace sym = micron::math::symbolic;
  sym::arena owner({ .max_nodes = 512, .max_symbols = 8, .max_text_bytes = 128 });
  const auto x = owner.symbol({ "x", 1 }, sym::assumptions::real);
  const auto sine = owner.function(sym::kind::sin, x.id);
  const auto zero = owner.integer(0);
  const auto ratio = owner.divide(sine.id, x.id);
  if ( !ratio || !zero ) return false;
  const auto limit = owner.limit(ratio.id, x.id, zero.id);
  const auto one = owner.integer(1);
  if ( !one || limit.id != one.id || owner.limit_at_infinity(owner.divide(x.id, x.id).id, x.id).id != one.id ) return false;
  const auto series = owner.taylor(sine.id, x.id, zero.id, 5);
  if ( !series || !owner.integrate(series.id, x.id) || !owner.integrate(owner.multiply(sine.id, x.id).id, x.id) ) return false;
  sym::arena copy(owner.configuration());
  if ( owner.clone_to(copy) != sym::error::none ) return false;
  auto moved = micron::move(copy);
  return moved.get(series.id) && !copy.integer(1);
}
}      // namespace

int
main()
{
  if ( !numbers() ) return 6;
  if ( !samples() ) return 7;
  if ( !systems() ) return 8;
  if ( !curves() ) return 9;
  if ( !directions() ) return 10;
  if ( !expressions() ) return 11;
  return 1;
}
