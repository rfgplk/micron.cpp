//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../../src/math/continuous_distributions.hpp"

#include "../snowball/snowball.hpp"

namespace
{
constexpr bool
near(f64 result, f64 expected, f64 tolerance = 2e-13)
{
  return micron::math::mk::manip::fabs(result - expected) <= tolerance * micron::math::mk::manip::fabs(expected);
}
}      // namespace

__micron_math_precise_begin int
main()
{
  using namespace micron::math;
  using namespace micron::math::statistics;
  constexpr auto nan = ieee::qnan_v<f64>();
  constexpr auto infinity = ieee::inf_v<f64>(0);

  sb::test_case("chi-square density and tail at even degrees agree with a finite exponential sum");
  for ( int k = 1; k <= 64; ++k ) {
    for ( const f64 x : { 0.125, 1., 3., 20., 77., 185., 777. } ) {
      const auto t = x * .5;
      f64 term = mk::exp_ns::exp<f64>(-t), tail = term;
      for ( int j = 1; j < k; ++j ) {
        term *= t / j;
        tail += term;
      }
      sb::require(near(chi_square_density(x, 2 * k), .5 * term, 1e-12));
      sb::require(near(chi_square_survival(x, 2 * k), tail, 1e-12));
      sb::require(near(chi_square_cumulative(x, 2 * k) + chi_square_survival(x, 2 * k), 1));
      if ( tail < .9 ) sb::require(near(chi_square_cumulative(x, 2 * k), 1 - tail));
    }
  }
  sb::end_test_case();

  sb::test_case("odd chi-square degrees, transition at the mean, probabilities and inverse");
  sb::require(near(chi_square_cumulative(1, 1), .6826894921370859) && near(chi_square_density(1, 1), .24197072451914335));
  sb::require(near(chi_square_cumulative(1, 3), .1987480430987992) && near(chi_square_density(1, 3), .24197072451914335));
  sb::require(near(chi_square_survival(1, 3), .8012519569012008));
  sb::require(near(chi_square_quantile(.95, 1), 3.841458820694124) && near(chi_square_quantile(.95, 10), 18.307038053275146));
  sb::require(near(chi_square_inverse_survival(.05, 1), 3.841458820694124));
  sb::require(near(chi_square_survival(chi_square_inverse_survival(1e-120, 11), 11), 1e-120, 1e-11));
  sb::require(near(chi_square_quantile(.5, 2), 1.3862943611198906));
  sb::require(near(chi_square_cumulative(1e10, 1e10), .5000018806319452, 2e-14));
  for ( const auto df : { 1., 2., 3., 5., 35., 200., 1000., 1e5, 16777215., 16777216., 1e10 } ) {
    f64 before = 0;
    for ( const auto p : { 1e-90, 1e-12, 1e-4, .05, .5, .99, 1 - 1e-12 } ) {
      const auto x = chi_square_quantile(p, df);
      sb::require(x > before && ieee::is_finite(x));
      sb::require(p > .5 ? near(chi_square_survival(x, df), 1 - p, 3e-9) : near(chi_square_cumulative(x, df), p, 3e-9));
      before = x;
    }
  }
  sb::end_test_case();

  sb::test_case("chi-square boundaries, subnormals, invalid parameters and contingency tables");
  sb::require(chi_square_density(0, 2) == .5 && chi_square_density(0, 3) == 0 && ieee::is_inf(chi_square_density(0, 1)));
  sb::require(chi_square_quantile(0, 1) == 0 && ieee::is_inf(chi_square_quantile(1, 5)));
  sb::require(chi_square_cumulative(infinity, 5) == 1 && chi_square_survival(infinity, 5) == 0);
  sb::require(chi_square_cumulative(0, 3) == 0 && chi_square_survival(0, 3) == 1);
  sb::require(chi_square_cumulative(0x1p-1074, 1) > 0 && ieee::is_finite(chi_square_density(0x1p-1074, 1)));
  sb::require(ieee::is_nan(chi_square_density(-1, 1)) && ieee::is_nan(chi_square_quantile(2, 2)));
  sb::require(ieee::is_nan(chi_square_cumulative(3, 0)) && ieee::is_nan(chi_square_survival(nan, 1)));
  sb::require(ieee::is_nan(chi_square_density(2, 1e10 + 1)) && ieee::is_nan(chi_square_quantile(nan, 3)));
  constexpr f64 observed[]{ 9, 7, 9, 7 }, expected[]{ 8, 8, 8, 8 }, zero[]{ 8, 8, 8, 0 };
  sb::require(near(chi_square_test({ observed, 4 }, { expected, 4 }, 2), .4795001221869535));
  sb::require(near(chi_square_test({ observed, 4 }, { expected, 4 }, 4), chi_square_survival(.5, 3)));
  sb::require(chi_square_test({ observed, 4 }, { observed, 4 }, 1) == 1);
  sb::require(ieee::is_nan(chi_square_test({ observed, 4 }, { zero, 4 }, 2)));
  sb::require(ieee::is_nan(chi_square_test({ observed, 3 }, { expected, 4 }, 2)));
  sb::require(ieee::is_nan(chi_square_test({ observed, 4 }, { expected, 4 }, 3)));
  sb::require(near(chi_square_test({ observed, 3 }, { expected, 3 }, 2, 1), chi_square_survival(.375, 1)));
  sb::require(ieee::is_nan(chi_square_test({ observed, 1 }, { expected, 1 }, 1, ~usize{})));
  sb::require(ieee::is_nan(chi_square_test({}, {}, 0)));
  sb::end_test_case();
  return 1;
}

__micron_math_precise_end
