//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../src/math/activation.hpp"
#include "../src/math/decimal.hpp"
#include "../src/math/geometry.hpp"
#include "../src/math/integrate/newton_cotes.hpp"
#include "../src/math/integrate/richardson.hpp"
#include "../src/math/integrate/romberg.hpp"
#include "../src/math/linalg/generic.hpp"
#include "../src/math/linalg/poly.hpp"
#include "../src/math/numeric.hpp"
#include "../src/math/quaternions/batched.hpp"
#include "../src/math/splines/batch.hpp"
#include "../src/math/splines/piecewise_1d.hpp"
#include "../src/math/student.hpp"
#include "../src/math/symbolic.hpp"
#include "../src/vector/vector.hpp"
#include "_math_bench.hpp"

namespace
{
using namespace micron::math;
using namespace math_bench;
namespace st = micron::math::statistics;
namespace dec = micron::math::linalg::decomp;
namespace sym = micron::math::symbolic;

alignas(64) f64 x[n], y[n], z[n], output[n * 2];
alignas(64) quaternions::quaternion<f64> rotations[n], normalized[n];
u64 bins[32];

void
statistics_bench()
{
  micron::raw_slice<f64> input{ y, n }, out{ output, n };
  measure("standardize[256]", 2048, [&](usize i) {
    if ( !st::standardize(input, out, .5, .25) ) __builtin_trap();
    return output[i];
  });
  const micron::raw_slice<const f64> a{ y, n }, b{ z, n };
  const char *names[]{ "student.paired[256]", "student.pooled[256]", "student.welch[256]" };
  for ( unsigned type = 1; type <= 3; ++type )
    measure(names[type - 1], 256, [&](usize) { return st::student_test(a, b, 2, st::student_samples(type)); });
  measure("f_test[256]", 256, [&](usize) { return st::f_test(a, b); });
  const micron::vector<f64> samples(n, -1.);
  micron::vector<f64> result(n, 0.);
  measure("elu.container[256]", 2048, [&](usize i) {
    activation::elu(samples, result, .5);
    return result[i];
  });
  measure("leaky_relu.container[256]", 2048, [&](usize i) {
    activation::leaky_relu(samples, result, .5);
    return result[i];
  });
  measure("gelu[256]", 256, [](usize i) {
    activation::gelu(y, output, n);
    return output[i];
  });
  measure("gelu_approx[256]", 256, [](usize i) {
    activation::gelu_approx(y, output, n);
    return output[i];
  });
  measure("ldexp.subnormal[256]", 2048, [](usize i) {
    for ( usize j = 0; j < n; ++j ) output[j] = micron::math::ldexp(double(y[j]), -1073);
    return output[i];
  });
  measure("modf[256]", 2048, [](usize i) {
    for ( usize j = 0; j < n; ++j ) {
      double whole;
      output[j] = micron::math::modf(double(y[j]), &whole);
      output[n + j] = whole;
    }
    return output[i] + output[n + i];
  });
  measure("bounded_power[256]", 1024, [](usize i) {
    u64 sum = 0;
    for ( usize j = 0; j < n; ++j ) {
      const auto power = micron::math::bounded_power(2 + (j & 7), (i + j) & 63, ~u64(0));
      sum += power.overflow ? 0 : micron::math::digits(power.value);
    }
    return f64(sum);
  });
  measure("fabsmax[256]", 4096, [](usize i) {
    for ( usize j = 0; j < n; ++j ) output[j] = micron::math::fabsmax(-x[j], y[j]);
    return output[i];
  });
  measure("gradient[256]", 4096, [](usize i) {
    gradient(y, n, output);
    return output[i];
  });
  measure("gradient_xy[256]", 4096, [](usize i) {
    gradient(x, y, n, output);
    return output[i];
  });
  measure("histogram[256x32]", 2048, [](usize i) {
    histogram<f64>(y, n, 0., 1., bins, 32);
    return bins[i % 32];
  });
  u64 ids[n];
  for ( usize i = 0; i < n; ++i ) ids[i] = u64(y[i] * 32);
  measure("bincount[256]", 4096, [&](usize i) {
    bincount(ids, n, bins, 32);
    return bins[i % 32];
  });
  measure("convolve[256x9]", 256, [](usize i) {
    convolve(y, n, z, 9, output);
    return output[i];
  });
  measure("correlate[256x9]", 256, [](usize i) {
    correlate(y, n, z, 9, output);
    return output[i];
  });
}

void
algebra_bench()
{
  dynmat<f64> a(12, 12), b(12, 12);
  for ( usize i = 0; i < a.size(); ++i ) {
    a[i] = y[i] + (i % 13 ? 0 : 6);
    b[i] = z[i];
  }
  const char *names[]{ "solve.partial_lu[12x12]", "solve.full_lu[12x12]", "solve.column_qr[12x12]", "solve.full_qr[12x12]",
                       "solve.minimum_norm[12x12]" };
  for ( unsigned policy = 0; policy < 5; ++policy )
    measure(names[policy], 128, [&](usize i) {
      auto r = dec::solve(a, b, dec::solve_method(policy), [] { return false; });
      if ( r.status != dec::solve_status::ok || r.rank != 12 ) __builtin_trap();
      return r.x[i % r.x.size()];
    });
  {
    auto tile = dynmat<f64>::filled(3, 5, 1.);
    dynmat<f64> blocks(36, 60);
    measure("kron[12x12,3x5]", 256, [&](usize i) {
      tile.at(2, 4) = y[i % n];
      if ( !linalg::kron(a, tile, blocks) || blocks.at(35, 59) != a.at(11, 11) * y[i % n] ) __builtin_trap();
      return blocks.at(i % 36, i % 60);
    });
    measure("matrix_norms[12x12]", 256, [&](usize i) {
      b.at(0, 0) = y[i % n];
      return linalg::trace(b) + linalg::frobenius_norm(b) + linalg::norm_l1_mat(b) + linalg::norm_inf_mat(b)
             + linalg::norm_p_mat(b, f64(3));
    });
  }
  measure("det[12]", 256, [&](usize) { return dec::det(a); });
  measure("rcond[12]", 128, [&](usize) { return dec::rcond(a); });
  dynvec<f64> nodes(64), values(64), coeffs(3);
  for ( usize i = 0; i < 64; ++i ) {
    nodes[i] = x[i] * 8 - 1;
    values[i] = y[i];
  }
  measure("polyfit[64x4]", 128, [&](usize i) {
    const auto fit = linalg::poly::polyfit(nodes, values, 3);
    if ( fit.size() != 4 ) __builtin_trap();
    return fit[i % 4];
  });
  measure("roots.quadratic", 1024, [&](usize i) {
    coeffs[0] = 1;
    coeffs[1] = -3 - y[i];
    coeffs[2] = 2;
    const auto r = linalg::poly::roots(coeffs);
    if ( !r.converged ) __builtin_trap();
    return r.re[i % 2];
  });
  measure("quaternions.normalize[256]", 2048, [](usize i) {
    quaternions::batched_normalize(rotations, normalized, n);
    return normalized[i].x;
  });
  measure("quaternions.in_place[256]", 1024, [](usize i) {
    normalized[i] = rotations[i];
    quaternions::batched_normalize(normalized, normalized, n);
    return normalized[i].w;
  });
  rotations[8] = { 1e200, 1e200, 1e200, 1e200 };
  measure("quaternions.one_extreme[256]", 1024, [](usize i) {
    quaternions::batched_normalize(rotations, normalized, n);
    return normalized[i].x;
  });
}

void
curves_bench()
{
  const auto cubic = splines::make_cubic<f64>({ x, n }, { y, n });
  const auto nearest = splines::make_nearest<f64>({ x, n }, { y, n });
  const auto step = splines::make_constant<f64>({ x, n }, { y, n });
  measure("cubic.clamped[2]", 1024, [](usize i) {
    auto s = splines::make_cubic<f64>({ x, 2 }, { y, 2 }, splines::bc_kind::clamped, z[i], y[i]);
    return splines::evaluate(s, x[1] / 2);
  });
  measure("cubic.integral[256]", 1024, [&](usize i) { return splines::integral(cubic, x[0], x[i]); });
  measure("cubic.derivative", 8192, [&](usize i) { return splines::derivative(cubic, x[i], 3); });
  measure("constant.nearest", 8192, [&](usize i) { return splines::evaluate(step, y[i]); });
  measure("nearest.sorted[256]", 1024, [&](usize i) {
    splines::evaluate_sorted(nearest, x, output, n);
    return output[i];
  });
  const auto fn = [](f64 t) { return 1 / (1 + t * t); };
  measure("newton_cotes.closed8", 4096, [&](usize i) { return integrate::newton_cotes<8, f64>(fn, 0., y[i], 32); });
  measure("newton_cotes.open8", 4096, [&](usize i) { return integrate::newton_cotes_open<8, f64>(fn, 0., y[i]); });
  measure("romberg", 2048, [&](usize i) {
    bool converged;
    const auto r = integrate::romberg<f64>(fn, 0., y[i], 1e-12, 10, converged);
    return r + converged;
  });
  measure("richardson", 2048, [&](usize i) {
    bool converged;
    const auto r = integrate::richardson::extrapolate<f64>(fn, y[i], 2., 2, 10, 1e-12, nullptr, converged);
    return r + converged;
  });
}

void
exact_bench()
{
  measure("arbuint.grow", 2048, [](usize i) {
    arbuint<> v(i + 1);
    v <<= 4096 + i;
    v += 1;
    return v.size();
  });
  measure("rational.reduce", 1024, [](usize i) { return make_rational((i + 1) * 3, 384).value.denominator().size(); });
  sym::arena owner;
  const auto t = owner.symbol({ "t", 1 }, sym::assumptions::real).id;
  const auto zero = owner.integer(0).id;
  const auto sine = owner.function(sym::kind::sin, t).id;
  const auto cube = owner.power(t, 3).id;
  const auto product = owner.multiply(cube, sine).id;
  const auto ratio = owner.divide(sine, t).id;
  const auto quotient = owner.divide(cube, owner.add(cube, t).id).id;
  const auto checked = [](sym::result result) {
    if ( !result ) __builtin_trap();
    return result.id;
  };
  measure("integrate.polynomial", 32, [&](usize) { return checked(owner.integrate(cube, t)); });
  measure("integrate.product", 16, [&](usize) { return checked(owner.integrate(product, t)); });
  measure("limit.sin", 64, [&](usize) { return checked(owner.limit(ratio, t, zero)); });
  measure("limit.infinity", 32, [&](usize) { return checked(owner.limit_at_infinity(quotient, t)); });
  measure("taylor.sin5", 32, [&](usize) { return checked(owner.taylor(sine, t, zero, 5)); });
}
}      // namespace

int
main()
{
  u32 state = 0x1678cb9a;
  for ( usize i = 0; i < n; ++i ) {
    state = state * 1664525u + 1013904223u;
    x[i] = f64(i) / n;
    y[i] = f64(1 + state % 65534) / 65536;
    z[i] = 2 * y[i] + x[i];
    rotations[i] = { x[i], y[i], z[i], 1 };
  }
  statistics_bench();
  algebra_bench();
  curves_bench();
  exact_bench();
  return 0;
}
