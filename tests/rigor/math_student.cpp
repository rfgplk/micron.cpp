//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../../src/array/array.hpp"
#include "../../src/math/student.hpp"
#include "../../src/vector/vector.hpp"

#include "../snowball/snowball.hpp"

namespace
{
constexpr bool
near(f64 result, f64 expected, f64 tolerance = 2e-13)
{
  return micron::math::mk::manip::fabs(result - expected) <= tolerance * micron::math::mk::manip::fabs(expected);
}
}      // namespace

__micron_math_precise_begin
int
main()
{
  using namespace micron::math;
  using namespace micron::math::statistics;
  constexpr auto nan = ieee::qnan_v<f64>();
  constexpr auto infinity = ieee::inf_v<f64>(0);

  sb::test_case("Student density and two tails agree with the Cauchy and two-degree formulas");
  sb::require(near(student_density(0, 1), .3183098861837907) && near(student_density(-1, 1), .15915494309189535));
  sb::require(near(student_cumulative(-1, 1), .25) && near(student_cumulative(1, 1), .75));
  sb::require(near(student_two_tailed(1, 1), .5) && near(student_two_tailed(0, 1), 1));
  const auto density = ieee::to_bits(student_density(1e155, 1));
  const auto expected = ieee::to_bits(f64(3.183098861838e-311));
  sb::require(density >= expected - 8 && density <= expected + 8 && student_two_tailed(1e300, 1) > 0);
  sb::require(near(student_two_tailed_quantile(1e-310, 2), 1e155));
  for ( int i = -128; i <= 128; ++i ) {
    const auto x = f64(i) / 8;
    const auto root = mk::pow_ns::sqrt<f64>(2 + x * x);
    sb::require(near(student_cumulative(x, 2), .5 + .5 * x / root));
    sb::require(near(student_density(x, 2), 1 / (root * root * root)));
    sb::require(near(student_cumulative(x, 7) + student_cumulative(-x, 7), 1));
  }
  sb::require(near(student_two_tailed_quantile(.05, 10), 2.228138851986275, 3e-11));
  sb::require(near(student_quantile(.75, 1), 1) && near(student_quantile(.25, 1), -1));
  sb::require(near(student_quantile(.975, 30), 2.042272456301238, 1e-10));
  sb::require(student_quantile(.5, 11) == 0 && student_cumulative(0, 3) == .5);
  sb::require(ieee::is_nan(student_two_tailed(-1, 1)) && ieee::is_nan(student_quantile(2, 1)));
  sb::require(ieee::is_nan(student_density(nan, 1)) && ieee::is_nan(student_cumulative(1, 0)));
  sb::require(student_cumulative(-infinity, 3) == 0 && student_cumulative(infinity, 3) == 1);
  sb::end_test_case();

  sb::test_case("F distribution finite polynomials, tail symmetry and extreme degree ratios");
  for ( int i = 1; i < 128; ++i ) {
    const auto x = f64(i) / 4;
    const auto t = x / (1 + x);
    sb::require(near(f_cumulative(x, 2, 2), t) && near(f_density(x, 2, 2), 1 / ((1 + x) * (1 + x))));
    sb::require(near(f_cumulative(x, 4, 4), t * t * (3 - 2 * t)));
    sb::require(near(f_density(x, 4, 4), 6 * x / ((1 + x) * (1 + x) * (1 + x) * (1 + x))));
    sb::require(near(f_survival(x, 5, 27), f_cumulative(1 / x, 27, 5), 1e-12));
  }
  sb::require(near(f_density(1, 1, 1), .15915494309189535) && near(f_cumulative(1, 1, 1), .5));
  sb::require(near(f_inverse_survival(.05, 5, 10), 3.3258345304130112, 1e-11));
  sb::require(near(f_quantile(.25, 2, 2), 1.0 / 3) && near(f_quantile(.75, 2, 2), 3));
  sb::require(f_density(0, 2, 3) == 1 && f_density(0, 3, 5) == 0 && ieee::is_inf(f_density(0, 1, 8)));
  sb::require(ieee::is_nan(f_density(-1, 2, 2)) && ieee::is_nan(f_survival(nan, 4, 4)));
  sb::require(ieee::is_nan(f_quantile(2, 3, 4)) && ieee::is_nan(f_inverse_survival(.5, 0, 1)));
  sb::require(f_cumulative(infinity, 2, 2) == 1 && f_survival(infinity, 2, 2) == 0);
  sb::end_test_case();

  sb::test_case("inverse roundtrips across asymmetric tails and degrees of freedom");
  for ( const auto df : { 1., 2., 3., 5., 35., 200., 1000., 1e5, 1e9 } ) {
    for ( const auto p : { 1e-90, 1e-12, 1e-4, .05, .5, .99, 1 - 1e-12 } ) {
      const auto t = student_two_tailed_quantile(p, df);
      sb::require(near(student_two_tailed(t, df), p, 5e-7));
      const auto f = f_quantile(p, 7, df);
      sb::require(p > .5 ? near(f_survival(f, 7, df), 1 - p, 5e-7) : near(f_cumulative(f, 7, df), p, 5e-7));
      sb::require(near(f_inverse_survival(p, df, 7), 1 / f, 5e-7));
    }
  }
  sb::end_test_case();

  sb::test_case("paired, pooled and Welch t tests and two-sided F test");
  constexpr f64 x[]{ 0, 2 }, y[]{ 0, 0 }, a[]{ 1, 2, 3 }, b[]{ 2, 4, 6 }, flat[]{ -1, -1, -1 };
  constexpr f64 big[]{ 1e307, 2e307, 3e307 }, large[]{ 2e307, 4e307, 6e307 };
  sb::require(near(student_test({ x, 2 }, { y, 2 }, 2, student_samples::paired), .5));
  sb::require(near(student_test({ x, 2 }, { y, 2 }, 1, student_samples::paired), .25));
  sb::require(near(student_test({ x, 2 }, { y, 2 }, 2, student_samples::equal_variance), 1 - 1 / mk::pow_ns::sqrt<f64>(3)));
  sb::require(near(student_test({ x, 2 }, { y, 2 }, 2, student_samples::unequal_variance), .5));
  for ( auto kind : { student_samples::paired, student_samples::equal_variance, student_samples::unequal_variance } ) {
    const auto simple = student_test({ a, 3 }, { b, 3 }, 2, kind);
    sb::require(near(student_test({ big, 3 }, { large, 3 }, 2, kind), simple));
    sb::require(near(student_test({ b, 3 }, { a, 3 }, 1, kind), .5 * simple));
  }
  sb::require(near(f_test({ a, 3 }, { b, 3 }), .4) && near(f_test({ large, 3 }, { big, 3 }), .4));
  const micron::array<f32, 3> left{ 1, 2, 3 };
  const micron::vector<f64> right{ 2, 4, 6 };
  sb::require(near(f_test(left, right), .4));
  sb::require(near(student_test(left, right, 2, student_samples::paired), 1 - mk::pow_ns::sqrt<f64>(6. / 7)));
  constexpr f64 shifted[]{ 0x1p53, 0x1p53 + 2 }, base[]{ 0x1p53, 0x1p53 };
  sb::require(near(student_test({ shifted, 2 }, { base, 2 }, 2, student_samples::unequal_variance), .5));
  sb::require(ieee::is_nan(f_test({ a, 3 }, { flat, 3 })) && ieee::is_nan(f_test({}, { a, 3 })));
  sb::require(ieee::is_nan(student_test({ a, 3 }, { a, 3 }, 2, student_samples::paired)));
  sb::require(ieee::is_nan(student_test({ a, 3 }, { x, 2 }, 2, student_samples::paired)));
  sb::require(ieee::is_nan(student_test({ a, 3 }, { x, 2 }, 0, student_samples::equal_variance)));
  sb::end_test_case();
  return 1;
}

__micron_math_precise_end
