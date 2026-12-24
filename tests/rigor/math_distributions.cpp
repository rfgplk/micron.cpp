//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../../src/math/distributions.hpp"
#include "../../src/math/discrete_distributions.hpp"
#include "../../src/math/inference.hpp"

#include "../snowball/snowball.hpp"

namespace
{

bool
near(f64 result, f64 expected, f64 tolerance = 1e-13) noexcept
{
  return micron::math::mk::manip::fabs(result - expected) <= tolerance;
}

}      // namespace

__micron_math_precise_begin
int
main()
{
  using namespace micron::math;
  using namespace micron::math::statistics;

  sb::test_case("standardization handles cancellation, extreme scales and invalid parameters");
  {
    constexpr f64 limit = 0x1.fffffffffffffp1023;
    sb::require(standardize(limit, -limit, limit) == 2 && standardize(-limit, limit, limit) == -2);
    sb::require(standardize(0x1p-1074, -0x1p-1074, 0x1p-1074) == 2);
    sb::require(standardize(0x1.0000000000001p52, 0x1p52, 4) == .25 && standardize(-3, -3, 5) == 0);
    sb::require(ieee::is_nan(standardize(1, 0, 0)) && ieee::is_nan(standardize(1, 0, -2)));
    sb::require(ieee::is_nan(standardize(ieee::inf_v<f64>(0), 0, 1)) && ieee::is_nan(standardize(1, ieee::qnan_v<f64>(), 1)));
  }
  sb::end_test_case();
  sb::test_case("normal density and cumulative probability support scale and infinite limits");
  sb::require(ieee::to_bits(normal_cumulative(-0.0)), ieee::to_bits(0.5));
  sb::require(near(normal_density(0), 0.3989422804014327) && near(normal_density(0, 0, 2), 0.19947114020071635));
  sb::require(near(normal_cumulative(1), 0.8413447460685429) && near(normal_cumulative(-1), 0.15865525393145705));
  sb::require(near(normal_cumulative(42, 40, 1.5), 0.9087887802741321));
  sb::require(near(normal_cumulative(1e308, -1e308, 1e308), 0.9772498680518208));
  sb::require(normal_cumulative(-ieee::inf_v<f64>(0)), 0.0);
  sb::require(normal_cumulative(ieee::inf_v<f64>(0)), 1.0);
  sb::require(normal_density(ieee::inf_v<f64>(0)), 0.0);
  sb::require(ieee::is_nan(normal_density(0, 0, 0)) && ieee::is_nan(normal_cumulative(0, 0, -1)));
  sb::require(ieee::is_nan(normal_cumulative(ieee::qnan_v<f64>())) && ieee::is_inf(normal_density(0, 0, 1e-310)));
  sb::require(normal_density(4e-309, 0, 1e-310) > 0);
  sb::end_test_case();

  sb::test_case("normal inverse retains both central precision and subnormal tail probabilities");
  sb::require(near(normal_quantile(.975), 1.959963984540054) && near(normal_quantile(.025), -1.959963984540054));
  sb::require(near(normal_quantile(.975, -1e308, 1e308) / 1e308, .959963984540054));
  volatile f64 negative_zero = ieee::from_bits<f64>(0x8000000000000000ull);
  sb::require(ieee::to_bits(normal_quantile(.5, negative_zero)), u64{ 0x8000000000000000 });
  const f64 below = mk::manip::nextafter<f64>(.5, 0), above = mk::manip::nextafter<f64>(.5, 1);
  sb::require(near(normal_quantile(below), -1.3914582123358836e-16, 1e-29));
  sb::require(near(normal_quantile(above), 2.782916424671767e-16, 1e-29));
  constexpr f64 tiniest = 0x1p-1074;
  sb::require(near(normal_quantile(1e-300), -0x1.286074064c26ep+5));
  sb::require(near(normal_quantile(tiniest), -0x1.33bd3f27fcd03p+5));
  sb::require(normal_cumulative(normal_quantile(tiniest)), tiniest);
  sb::require(normal_cumulative(-38), 0x0.00000037b23b8p-1022);
  sb::require(ieee::to_bits(normal_quantile(0)), ieee::to_bits(-ieee::inf_v<f64>(0)));
  sb::require(ieee::to_bits(normal_quantile(1)), ieee::to_bits(ieee::inf_v<f64>(0)));
  sb::require(ieee::is_nan(normal_quantile(-.1)) && ieee::is_nan(normal_quantile(.75, 4, -1))
              && ieee::is_nan(normal_quantile(ieee::qnan_v<f64>())));
  sb::end_test_case();
  sb::test_case("lognormal tails retain the density Jacobian and the inverse probability");
  {
    sb::require(near(lognormal_density(4, 3.5, 1.2), 0x1.20a58e654832fp-6));
    sb::require(near(lognormal_cumulative(4, 3.5, 1.2), .03908355570680047));
    sb::require(near(lognormal_quantile(.03908355570680047, 3.5, 1.2), 4));
    sb::require(near(lognormal_quantile(.039084, 3.5, 1.2), 4.000025218680635, 1e-12));
    constexpr f64 tiny = 0x1p-1074, tail_density = 0x1.3eac0ae4a4838p-126;
    sb::require(near(lognormal_density(1e-310, -673.8013788281542) / tail_density, 1, 4e-12));
    sb::require(lognormal_cumulative(lognormal_quantile(tiny)), tiny);
    sb::require(lognormal_cumulative(-1), f64(0));
    sb::require(lognormal_cumulative(ieee::inf_v<f64>(0)), f64(1));
    sb::require(lognormal_density(-0.), f64(0));
    sb::require(lognormal_density(ieee::inf_v<f64>(0)), f64(0));
    sb::require(lognormal_quantile(0), f64(0));
    sb::require(ieee::is_inf(lognormal_quantile(1)) && ieee::is_inf(lognormal_quantile(.5, 1000)));
    sb::require(ieee::is_nan(lognormal_density(1, 0, 0)) && ieee::is_nan(lognormal_cumulative(0, 0, -1))
                && ieee::is_nan(lognormal_cumulative(ieee::qnan_v<f64>())) && ieee::is_nan(lognormal_quantile(1.1)));
  }
  sb::end_test_case();
  sb::test_case("exponential probabilities preserve the zero boundary, tiny probabilities and scaled tails");
  {
    constexpr f64 tiny = 0x1p-1074;
    sb::require(exponential_density(-1) == 0 && exponential_density(-0., 10) == 10 && exponential_cumulative(-0.) == 0);
    sb::require(near(exponential_density(.2, 10), 1.3533528323661268) && near(exponential_cumulative(.2, 10), .8646647167633873));
    sb::require(near(exponential_quantile(.8646647167633873, 10), .2));
    sb::require(exponential_cumulative(tiny) == tiny && exponential_quantile(tiny) == tiny);
    sb::require(near(exponential_density(1e-297, 1e300) / 5.0759588975489893e-135, 1, 4e-13));
    const f64 infinity = ieee::inf_v<f64>(0);
    sb::require(exponential_density(infinity) == 0 && exponential_cumulative(infinity) == 1
                && ieee::inf_sign(exponential_quantile(1)) == 1);
    sb::require(ieee::is_nan(exponential_density(1, infinity)) && ieee::is_nan(exponential_cumulative(1, 0))
                && ieee::is_nan(exponential_cumulative(ieee::qnan_v<f64>())) && ieee::is_nan(exponential_quantile(-.1)));
  }
  sb::end_test_case();

  sb::test_case("Weibull probabilities handle singular density, extreme ratios and narrow shapes");
  {
    const f64 infinity = ieee::inf_v<f64>(0);
    sb::require(ieee::inf_sign(weibull_density(0, .5)) == 1 && weibull_density(0, 1, 2) == .5 && weibull_density(0, 2) == 0
                && weibull_density(-1, .5) == 0 && weibull_cumulative(-0., .5) == 0);
    sb::require(near(weibull_density(2.5, 1.7, 3.2), .23163475833104759) && near(weibull_cumulative(2.5, 1.7, 3.2), .48173513867412687));
    sb::require(near(weibull_quantile(.48173513867412687, 1.7, 3.2), 2.5));
    sb::require(near(weibull_density(1e-310, .01, 1e300) / 7.943276037671898e301, 1, 6e-13));
    sb::require(near(weibull_cumulative(1e-310, .01, 1e300) / 7.943279192456925e-7, 1, 4e-13));
    sb::require(near(weibull_quantile(1e-300, .5, 1e308) / 1e-292, 1, 6e-13));
    sb::require(near(weibull_quantile(0x1.fffffffffffffp-1, 2.4, 1.25), 5.610939260971699));
    sb::require(near(weibull_density(0x1.0000000000001p0, 0x1p53) / 4.112940660431385e13, 1, 4e-13)
                && near(weibull_cumulative(0x1.0000000000001p0, 0x1p53), .9993820210106689));
    sb::require(weibull_density(infinity) == 0 && weibull_cumulative(infinity) == 1 && ieee::inf_sign(weibull_quantile(1)) == 1);
    sb::require(ieee::is_nan(weibull_density(1, 0)) && ieee::is_nan(weibull_cumulative(1, 1, infinity))
                && ieee::is_nan(weibull_density(ieee::qnan_v<f64>())) && ieee::is_nan(weibull_quantile(2)));
  }
  sb::end_test_case();

  sb::test_case("one-sample z tails retain cancellation and tiny standard errors");
  {
    constexpr f64 sample[]{ 3, 5, 7 };
    sb::require(near(z_test({ sample, 3 }, 3), .0416322583317752) && near(z_test({ sample, 3 }, 3, 2), .0416322583317752));
    sb::require(near(z_test({ sample, 3 }, 7), .9583677416682248));
    constexpr f64 tail[]{ 38 }, flat[]{ -8, -8 }, wide[]{ 1e308, 1e308 };
    sb::require(z_test({ tail, 1 }, 0, 1), f64(0x0.00000037b23b8p-1022));
    sb::require(z_test({ flat, 2 }, -8, 1), f64(.5));
    sb::require(ieee::is_nan(z_test({ flat, 2 }, -8)) && ieee::is_nan(z_test({ tail, 1 }, 38)));
    sb::require(ieee::is_nan(z_test({}, 0, 1)) && ieee::is_nan(z_test({ flat, 2 }, -8, 0)));
    sb::require(near(z_test({ wide, 2 }, -1e308, 1e308), 0.002338867490523633));
    constexpr f64 centered[]{ 0x1p500, 0x1.0000000000001p500 };
    sb::require(near(z_test({ centered, 2 }, 0x1p500, 0x1p448), .23975006109347674));
    sb::require(near(z_test({ centered, 2 }, 0x1p500), .15865525393145705));
    constexpr f64 cancelled[]{ 0x1p1023, 0x1p-1072, -0x1p1023 };
    sb::require(near(z_test({ cancelled, 3 }, 0x1p-1074, 0x1p-1074), .2818514308253865));
  }
  sb::end_test_case();

  sb::test_case("normal confidence widths retain significance thresholds at both binary64 edges");
  sb::require(near(normal_confidence(.05, 2.5, 50), .6929519121748386));
  sb::require(near(normal_confidence(.05, 1e308, 4) / 1e308, .979981992270027));
  sb::require(near(normal_confidence(0x1p-1074, 1, 1), 0x1.33e21dc3f3bd8p+5));
  sb::require(near(normal_confidence(0x1.fffffffffffffp-1, 1, 1), 1.3914582123358836e-16, 1e-29));
  sb::require(ieee::is_nan(normal_confidence(0, 1, 10)) && ieee::is_nan(normal_confidence(1, 1, 10))
              && ieee::is_nan(normal_confidence(.05, 1, 0)) && ieee::is_nan(normal_confidence(.05, -1, 12)));
  sb::end_test_case();
  sb::test_case("closed binomial ranges retain the upper tail and negative binomial stopping times");
  {
    static_assert(binomial_interval(4, .5, 1, 3) == .875);
    static_assert(negative_binomial_mass(2, 2, .5) == .1875);
    static_assert(negative_binomial_cumulative(2, 2, .5) == .6875);
    for ( const f64 p : { 0., .125, .32, .5, .99, 1. } ) {
      f64 mass[82]{ 1 }, stopped[82]{};
      for ( u32 n = 0; n <= 80; ++n ) {
        for ( u32 r = 1; r <= n + 1; ++r ) {
          const auto halt = p * mass[r - 1];
          stopped[r] += halt;
          sb::require(near(negative_binomial_mass(n + 1 - r, r, p), halt));
          sb::require(near(negative_binomial_cumulative(n + 1 - r, r, p), stopped[r]));
        }
        for ( u32 lo = 0; lo <= n; ++lo ) {
          f64 sum = 0;
          for ( u32 hi = lo; hi <= n; ++hi ) {
            sum += mass[hi];
            if ( n < 12 || n == 80 || hi == n )
              sb::require(near(binomial_interval(n, p, lo, hi), sum));
          }
        }
        for ( u32 j = n + 1; j; --j ) mass[j] = mass[j] * (1 - p) + mass[j - 1] * p;
        mass[0] *= 1 - p;
      }
    }
    sb::require(near(binomial_interval(100, .5, 98, 99) * 0x1p100, 5050, 1e-9));
    sb::require(ieee::is_nan(binomial_interval(5, .5, 3, 2)) && ieee::is_nan(binomial_interval(5, 1.01, 0, 1)));
    sb::require(ieee::is_nan(negative_binomial_mass(0, 0, .5)) && ieee::is_nan(negative_binomial_cumulative(~u32(0), 1, .5)));
  }
  sb::end_test_case();
  sb::test_case("hypergeometric counts match sequential sampling without replacement");
  {
    static_assert(hypergeometric_mass(1, 2, 2, 4) == 4.0 / 6);
    static_assert(hypergeometric_cumulative(1, 2, 2, 4) == 5.0 / 6);
    for ( u32 n : { 0u, 1u, 9u, 27u, 54u, 75u, 100u } )
      for ( u32 marked = 0; marked <= n; ++marked ) {
        f64 mass[102]{ 1 };
        for ( u32 draw = 0; draw <= n; ++draw ) {
          f64 cdf = 0;
          for ( u32 k = 0; k <= draw + 1; ++k ) {
            cdf += mass[k];
            sb::require(near(hypergeometric_mass(k, draw, marked, n), mass[k]));
            sb::require(near(hypergeometric_cumulative(k, draw, marked, n), cdf));
          }
          if ( draw == n ) break;
          for ( u32 j = draw + 1; j-- > 0; ) {
            if ( !mass[j] ) continue;
            // Compute both transitions independently so an exhausted
            // category leaves exactly zero mass at impossible states.
            const auto remaining = n - draw, good = marked - j;
            mass[j + 1] += mass[j] * good / remaining;
            mass[j] = mass[j] * (remaining - good) / remaining;
          }
        }
      }
    sb::require(near(hypergeometric_mass(1, 1000, 1, 1000000000) * 1e6, 1, 1e-12));
    sb::require(ieee::is_nan(hypergeometric_mass(0, 2, 0, 1)) && ieee::is_nan(hypergeometric_cumulative(0, 0, 3, 2)));
  }
  sb::end_test_case();
  sb::test_case("binomial mass, cumulative probability and inverse agree with independent Bernoulli convolution");
  {
    static_assert(binomial_mass(2, 4, .5) == .375);
    static_assert(binomial_quantile(.6875, 4, .5) == 2);
    static_assert(binomial_quantile(.5625, 2, .25) == 0);
    static_assert(binomial_quantile(.984375, 2, .125) == 1);
    u32 seed = 0x9ca5e2d1;
    for ( u32 trial = 0; trial < 160; ++trial ) {
      seed = seed * 1664525u + 1013904223u;
      const u32 n = 1 + seed % 120;
      const f64 p = f64(1 + ((seed >> 8) % 255)) / 256, alpha = f64(1 + ((seed >> 16) % 253)) / 255;
      f64 reference[121]{ 1 };
      for ( u32 i = 1; i <= n; ++i ) {
        for ( u32 j = i; j; --j ) reference[j] = reference[j] * (1 - p) + reference[j - 1] * p;
        reference[0] *= 1 - p;
      }
      f64 total = 0, previous = 0;
      u32 inverse = 0;
      for ( u32 k = 0; k <= n; ++k ) {
        total += reference[k];
        if ( total < alpha ) ++inverse;
        const f64 mass = binomial_mass(k, n, p), cdf = binomial_cumulative(k, n, p);
        sb::require(near(mass, reference[k], 4e-13 * reference[k] + 0x1p-1074) && near(cdf, total, 2e-14));
        sb::require(previous <= cdf && cdf <= 1);
        previous = cdf;
      }
      sb::require(binomial_quantile(alpha, n, p) == inverse);
    }
    sb::require(binomial_cumulative(3, 10, .5) == .171875 && binomial_quantile(.171875, 10, .5) == 3);
    sb::require(binomial_quantile(mk::manip::nextafter<f64>(.171875, 1), 10, .5) == 4);
    sb::require(binomial_quantile(0, 20, 1) == 0 && binomial_quantile(1, 20, 0) == 0 && binomial_quantile(.5, 20, 1) == 20);
    sb::require(binomial_mass(1, 0, 1) == 0 && binomial_mass(0, 0, 1) == 1 && binomial_cumulative(4, 3, 1) == 1);
    sb::require(ieee::is_nan(binomial_mass(1, 2, -.1)) && ieee::is_nan(binomial_cumulative(1, 2, 2))
                && ieee::is_nan(binomial_quantile(ieee::qnan_v<f64>(), 2, .5)));
  }
  sb::end_test_case();
  sb::test_case("Poisson distribution agrees with the exponential series at every count through 100");
  {
    for ( f64 mean : { .001, .5, 1., 2., 4.5, 10., 50., 99.5, 200. } ) {
      f64 term = mk::exp_ns::exp<f64>(-mean), total = 0;
      for ( u32 k = 0; k <= 100; ++k ) {
        total += term;
        sb::require(near(poisson_mass(k, mean), term, 2e-13 * term));
        sb::require(near(poisson_cumulative(k, mean), total, 2e-13 * total));
        term *= mean / (k + 1);
      }
      for ( f64 alpha : { 0x1p-40, .1, .5, .99, 1 - 0x1p-36 } ) {
        const f64 quantile = poisson_quantile(alpha, mean);
        sb::require(quantile >= 0 && quantile < 500 && poisson_cumulative(u32(quantile), mean) >= alpha);
        sb::require(!quantile || poisson_cumulative(u32(quantile) - 1, mean) < alpha);
      }
    }
    sb::require(poisson_cumulative(2, 0) == 1 && poisson_mass(0, -0.) == 1 && poisson_mass(1, 0) == 0);
    sb::require(poisson_quantile(0, 4) == 0 && poisson_quantile(1, 0) == 0 && ieee::is_inf(poisson_quantile(1, 1)));
    sb::require(ieee::is_nan(poisson_mass(2, -.5)) && ieee::is_nan(poisson_cumulative(0, ieee::inf_v<f64>(0)))
                && ieee::is_nan(poisson_quantile(.1, 1e15)) && ieee::is_nan(poisson_quantile(1.1, 1)));
  }
  sb::end_test_case();
  sb::test_case("discrete tails retain small probabilities and avoid factorial overflow at large counts");
  {
    sb::require(near(binomial_mass(500000, 1000000, .5), .0007978843613317501, 1e-17));
    sb::require(near(binomial_cumulative(500000, 1000000, .5), .5 + .5 * binomial_mass(500000, 1000000, .5), 1e-14));
    sb::require(binomial_cumulative(2147483647, ~u32{ 0 }, .5) == .5);
    sb::require(binomial_mass(0, 1074, .5) == 0x1p-1074 && binomial_cumulative(0, 1074, .5) == 0x1p-1074);
    sb::require(binomial_quantile(0x1p-1074, 1074, .5) == 0);
    sb::require(near(binomial_mass(1, 1000000, 1e-20), 1e-14, 1e-26));
    sb::require(near(poisson_mass(1000000, 1000000), .00039894224715624404, 1e-17));
    sb::require(near(poisson_cumulative(1000000, 1000000), .5002659614862837, 1e-13));
    sb::require(poisson_cumulative(~u32{ 0 }, 42) == 1 && poisson_cumulative(100, 1e308) == 0);
    sb::require(poisson_mass(1, 0x1p-1074) == 0x1p-1074 && poisson_mass(0, 745) == 0x1p-1074);
  }
  sb::end_test_case();
  return 1;
}

__micron_math_precise_end
