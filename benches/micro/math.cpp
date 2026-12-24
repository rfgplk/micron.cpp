//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../../src/math/activation.hpp"
#include "../../src/math/blas/level1.hpp"
#include "../../src/math/branchless.hpp"
#include "../../src/math/decimal.hpp"
#include "../../src/math/geometry.hpp"
#include "../../src/math/numeric.hpp"
#include "../../src/math/quaternions/rotations.hpp"
#include "../../src/math/student.hpp"
#include "../_math_bench.hpp"

namespace
{
using namespace micron::math;
using namespace math_bench;
namespace st = micron::math::statistics;
namespace geo = micron::math::geometry;
namespace quat = micron::math::quaternions;
using v = vec<f64, 3>;
using q = quat::quaternion<f64>;

alignas(64) f64 x[n], y[n], values_wide[n];
alignas(64) u64 integers[n];
alignas(64) v directions[n];
char buffer[32];
f64 differences[n - 1];

f64
digits(decimal_result result)
{
  if ( !result || !result.size ) __builtin_trap();
  return result.size + buffer[result.size - 1];
}

void
numbers()
{
  measure("binary64_to_shortest", 16384, [](usize i) { return digits(binary64_to_shortest(buffer, sizeof(buffer), values_wide[i])); });
  measure("binary64_to_scientific", 4096,
          [](usize i) { return digits(binary64_to_scientific(buffer, sizeof(buffer), values_wide[i], { 8 })); });
  measure("integer_to_scientific", 16384,
          [](usize i) { return digits(integer_to_scientific(buffer, sizeof(buffer), integers[i], { 8 })); });
  measure("abs32", 262144, [](usize i) { return branchless::abs32(i32(integers[i])); });
  measure("abs64", 262144, [](usize i) { return branchless::abs64(i64(integers[i])); });
  measure("fsqrt.f32", 65536, [](usize i) { return fsqrt(float(y[i])); });
  measure("fsqrt.f64", 65536, [](usize i) { return fsqrt(double(y[i])); });
  measure("log1p.f32", 32768, [](usize i) { return mk::log_ns::log1p<f32>(f32(y[i]) * 0x1p-10f); });
  measure("log1p.f64", 32768, [](usize i) { return mk::log_ns::log1p<f64>(y[i] * 0x1p-40); });
  measure("bounded_comb", 16384, [](usize i) { return bounded_comb(48 + integers[i] % 19, 17, ~u64(0)).value; });
  measure("bounded_perm", 65536, [](usize i) { return bounded_perm(10 + integers[i] % 11, 10, ~u64(0)).value; });
  measure("bounded_double_factorial", 65536, [](usize i) { return bounded_double_factorial(integers[i] % 34, ~u64(0)).value; });
  measure("combinations", 8192, [](usize i) { return combinations(100 + integers[i] % 500, 35); });
  measure("combinations_with_repetition", 8192, [](usize i) { return combinations_with_repetition(30 + integers[i] % 32, 12); });
  measure("permutations", 8192, [](usize i) { return permutations(30 + integers[i] % 32, 20); });
  measure("permutations_with_repetition", 32768, [](usize i) { return permutations_with_repetition(3, integers[i] % 200); });
  measure("double_factorial_real", 8192, [](usize i) { return double_factorial_real(35 + integers[i] % 64); });
  measure("multinomial", 8192, [](usize i) {
    const u64 groups[]{ 5, 6, 8, integers[i] % 10 };
    return multinomial(groups, 4);
  });
  measure("interp", 65536, [](usize i) { return interp(y[i], x, y, n); });
  measure("diff[256]", 8192, [](usize i) {
    diff(y, n, differences);
    return differences[i % (n - 1)];
  });
  measure("gelu", 32768, [](usize i) { return activation::gelu(f64(16 * y[i] - 8)); });
  measure("gelu_approx", 32768, [](usize i) { return activation::gelu_approx(f64(16 * y[i] - 8)); });
  measure("rotg", 65536, [](usize i) {
    f64 a = y[i], b = x[i], c, s;
    blas::level1::rotg(a, b, c, s);
    return a + b + c + s;
  });
  measure("rotmg", 32768, [](usize i) {
    f64 a = y[i], b = x[i], c = 1, param[5]{};
    blas::level1::rotmg<f64>(a, b, c, y[i], param);
    return a + b + c + param[0] + param[1] + param[2] + param[3] + param[4];
  });
  measure("rotm", 65536, [](usize i) {
    const f64 param[5]{ -1, .6, -.8, .8, .6 };
    f64 a = x[i], b = y[i];
    blas::level1::rotm<f64>(1, &a, 1, &b, 1, param);
    return a + b;
  });
}

void
probabilities()
{
  measure("student_density", 8192, [](usize i) { return st::student_density(8 * y[i] - 4, 17); });
  measure("student_cumulative", 4096, [](usize i) { return st::student_cumulative(8 * y[i] - 4, 17); });
  measure("student_two_tailed", 4096, [](usize i) { return st::student_two_tailed(4 * y[i], 11); });
  measure("student_quantile", 256, [](usize i) { return st::student_quantile(y[i], 17); });
  measure("student_two_tailed_quantile", 256, [](usize i) { return st::student_two_tailed_quantile(y[i], 11); });
  measure("student_two_tailed_quantile.df2", 1024, [](usize i) { return st::student_two_tailed_quantile(y[i], 2); });
  measure("f_density", 8192, [](usize i) { return st::f_density(4 * y[i], 7, 13); });
  measure("f_cumulative", 4096, [](usize i) { return st::f_cumulative(4 * y[i], 7, 13); });
  measure("f_survival", 4096, [](usize i) { return st::f_survival(4 * y[i], 7, 13); });
  measure("f_quantile", 256, [](usize i) { return st::f_quantile(y[i], 7, 13); });
  measure("f_inverse_survival", 256, [](usize i) { return st::f_inverse_survival(y[i], 7, 13); });
  measure("binomial_interval", 2048, [](usize i) { return st::binomial_interval(100, y[i], 35, 44); });
  measure("negative_binomial_mass", 2048, [](usize i) { return st::negative_binomial_mass(31, 8, y[i]); });
  measure("negative_binomial_cumulative", 2048, [](usize i) { return st::negative_binomial_cumulative(31, 8, y[i]); });
  measure("hypergeometric_mass", 2048, [](usize i) { return st::hypergeometric_mass(i % 30, 60, 120, 500); });
  measure("hypergeometric_cumulative", 2048, [](usize i) { return st::hypergeometric_cumulative(i % 30, 60, 120, 500); });
}

void
geometry_bench()
{
  measure("box.center", 65536, [](usize i) { return geo::aligned_box<f64, 3>{ {}, directions[i] }.center().data[i % 3]; });
  measure("box.volume", 32768, [](usize i) { return geo::aligned_box<f64, 3>{ {}, directions[i] }.volume(); });
  measure("unit_orthogonal", 32768, [](usize i) { return geo::unit_orthogonal(directions[i]).data[i % 3]; });
  measure("plane.normalized", 32768, [](usize i) { return geo::hyperplane<f64, 3>{ directions[i], 1 }.normalized().offset; });
  measure("plane.through3", 32768,
          [](usize i) { return geo::hyperplane<f64, 3>::through3(v{}, directions[i], v{ 0, 0, 1 }).normal.data[0]; });
  measure("line.distance", 32768, [](usize i) { return geo::parametrized_line<f64, 3>{ {}, directions[i] }.distance(v{ 1, 2, 3 }); });
  measure("line.intersection", 32768, [](usize i) {
    const geo::parametrized_line<f64, 3> line{ {}, directions[i] };
    const geo::hyperplane<f64, 3> h{ { 0, 0, 1 }, -3 };
    return line.parallel(h) ? f64(0) : line.intersection_point(h).data[0];
  });
  measure("perspective_projection", 16384,
          [](usize i) { return geo::perspective_projection(y[i], f64(1.5), y[i], f64(100)).M.data[i % 16]; });
  measure("orthographic_projection", 32768,
          [](usize i) { return geo::orthographic_projection(-y[i], y[i], -x[i], x[i], y[i], f64(100)).M.data[i % 16]; });
  measure("frustum", 32768, [](usize i) { return geo::frustum(-y[i], y[i], -x[i], x[i], y[i], f64(100)).M.data[i % 16]; });
  measure("look_at", 16384, [](usize i) { return geo::look_at(v{}, directions[i], v{ 0, 1, 0 }).M.data[i % 16]; });
  measure("look_at.f32", 16384, [](usize i) {
    using v3f = vec<f32, 3>;
    return geo::look_at(v3f{}, v3f{ f32(x[i]), f32(y[i]), 1 }, v3f{ 0, 1, 0 }).M.data[i % 16];
  });
  measure("quaternion.magnitude", 65536, [](usize i) { return q{ x[i], y[i], 2, 3 }.magnitude(); });
  measure("quaternion.normalized", 65536, [](usize i) { return q{ x[i], y[i], 2, 3 }.normalized().y; });
  measure("quaternion.inverse", 65536, [](usize i) { return quat::inverse(q{ x[i], y[i], 2, 3 }).y; });
  measure("from_axis_angle", 16384, [](usize i) { return quat::from_axis_angle<f64>(x[i], y[i], 1, y[i]).x; });
  measure("to_axis_angle", 16384, [](usize i) { return quat::to_axis_angle(q{ x[i], y[i], 1, 2 }).angle; });
  measure("from_two_vectors", 16384, [](usize i) { return quat::from_two_vectors<f64>({ x[i], y[i], 1 }, { 1, 2, 3 }).w; });
}
}      // namespace

int
main()
{
  u64 state = 0x7d690ad512b6e3ull;
  for ( usize i = 0; i < n; ++i ) {
    state = state * 6364136223846793005ull + 1442695040888963407ull;
    integers[i] = state;
    x[i] = f64(i + 1) / n;
    y[i] = f64(1 + state % 65534) / 65536;
    values_wide[i] = ieee::from_bits<f64>(state & 0xffefffffffffffffull);
    directions[i] = v{ x[i], y[i], y[i] + 1 };
  }
  numbers();
  probabilities();
  geometry_bench();
  return 0;
}
