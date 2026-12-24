//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "discrete_distributions.hpp"
#include "statistics.hpp"

#include "__precision.hpp"

__micron_math_precise_begin namespace micron::math::statistics
{

  namespace detail
  {

  // Stirling residual log Gamma(a) - ((a-1/2) log a - a + log sqrt(2 pi)).
  // Apply the gamma recurrence to bring fractional arguments into the range
  // of the same asymptotic expansion used for discrete probabilities.
  constexpr f64
  gamma_residual(f64 a) noexcept
  {
    if ( a >= 16 ) return stirling_error(a);
    if ( a == u32(a) ) return factorial_correction(u32(a));
    f64 correction = 0;
    while ( a < 16 ) {
      correction += (a + .5) * mk::log_ns::log1p<f64>(1 / a) - 1;
      ++a;
    }
    return correction + stirling_error(a);
  }

  // log(x^a exp(-x) / Gamma(a)), with the leading cancellation removed.
  constexpr f64
  gamma_factor(f64 a, f64 x) noexcept
  {
    return .5 * mk::log_ns::log<f64>(a) - log_sqrt_two_pi - gamma_residual(a) - deviance(a, x);
  }

  constexpr f64
  bounded_probability(f64 p) noexcept
  {
    return p < 0 ? 0 : p > 1 ? 1 : p;
  }

  // Taylor coefficients for (mu / eta)^p about mu=0, DLMF 8.12.1-2.
  // Differentiate the power of 2*(mu-log1p(mu))/mu^2 term by term.
  template<int P> struct transition_series {
    f64 coefficients[13]{};

    consteval transition_series()
    {
      coefficients[0] = 1;
      for ( int n = 1; n <= 12; ++n ) {
        for ( int j = 1; j <= n; ++j ) {
          const f64 c = (j & 1 ? -2.0 : 2.0) / (j + 2);
          coefficients[n] += ((1 - .5 * P) * j - n) * c * coefficients[n - j];
        }
        coefficients[n] /= n;
      }
    }

    constexpr f64
    tail(f64 mu) const noexcept
    {
      f64 result = 0;
      for ( int n = 12; n >= P; --n ) result = result * mu + coefficients[n];
      return result;
    }
  };

  // Uniform transition expansion, DLMF 8.12.3, 8.12.4, 8.12.7 and 8.12.9.
  // For a >= 2^23 and deviance <= 800, |mu| < .015. Expand c0 and c1
  // directly in mu to avoid subtracting singular terms at the mean.
  constexpr f64
  gamma_transition(f64 a, f64 x, bool upper) noexcept
  {
    const auto d = deviance(a, x);
    if ( d > 800 ) return (x < a) == upper ? 1 : 0;
    const auto mu = (x - a) / a;
    static constexpr transition_series<1> linear;
    static constexpr transition_series<3> cubic;
    const auto correction = -linear.tail(mu) + cubic.tail(mu) / a;
    const auto adjustment = correction * mk::exp_ns::exp<f64>(-d - log_sqrt_two_pi) / mk::pow_ns::sqrt<f64>(a);
    const auto z = (x < a ? -1 : 1) * mk::pow_ns::sqrt<f64>(d);
    return bounded_probability(.5 * mk::special::erfc<f64>(upper ? z : -z) + (upper ? adjustment : -adjustment));
  }

  constexpr f64
  gamma_probability(f64 a, f64 x, bool upper) noexcept
  {
    if ( x == 0 ) return upper ? 1 : 0;
    if ( ieee::is_inf(x) ) return upper ? 0 : 1;
    if ( a == 1 ) return upper ? mk::exp_ns::exp<f64>(-x) : -mk::exp_ns::expm1<f64>(-x);
    if ( a == .5 ) {
      const auto root = mk::pow_ns::sqrt<f64>(x);
      return upper ? mk::special::erfc<f64>(root) : mk::special::erf<f64>(root);
    }
    if ( a >= 0x1p23 ) return gamma_transition(a, x, upper);
    const auto exponent = gamma_factor(a, x);
    if ( exponent < -800 ) return (x < a) == upper ? 1 : 0;
    const bool lower = x < a + 1;
    f64 factor = 0;
    if ( lower ) {
      // Positive lower-gamma series, DLMF 8.7.3.
      compensated_sum<f64> sum;
      f64 term = 1 / a;
      sum.add(term);
      for ( unsigned i = 1; i <= 65536; ++i ) {
        term *= x / (a + i);
        sum.add(term);
        if ( term < 0x1p-55 * sum.sum ) {
          factor = sum.total();
          break;
        }
      }
    } else {
      // The contracted upper-gamma continued fraction from DLMF 8.9.2.
      f64 b = (x - a) + 1, d = 1 / b, c = 0x1p500, product = d;
      for ( unsigned j = 1; j <= 65536; ++j ) {
        const auto numerator = j * (a - j);
        b += 2;
        d = 1 / (b + numerator * d);
        c = b + numerator / c;
        const auto change = c * d;
        product *= change;
        if ( mk::manip::fabs(change - 1) <= 0x1p-51 ) {
          factor = product;
          break;
        }
      }
    }
    if ( !(factor > 0) ) return ieee::qnan_v<f64>();
    const auto p
        = exponent < -680 ? mk::exp_ns::exp<f64>(exponent + mk::log_ns::log<f64>(factor)) : mk::exp_ns::exp<f64>(exponent) * factor;
    return bounded_probability(upper == lower ? 1 - p : p);
  }

  // The positive IEEE encodings increase monotonically. Bisection in this
  // order bounds work even for subnormal probabilities and widely spaced roots.
  template<typename Probability>
  constexpr f64
  positive_quantile(f64 probability, f64 limit, const Probability &cdf, bool survival = false) noexcept
  {
    const bool upper = (probability > .5) != survival;
    const auto target = probability > .5 ? 1 - probability : probability;
    u64 low = 0, high = ieee::to_bits(limit);
    while ( high - low > 1 ) {
      const auto mid = low + (high - low) / 2;
      const auto p = cdf(ieee::from_bits<f64>(mid), upper);
      if ( ieee::is_nan(p) ) return p;
      if ( upper ? p > target : p < target )
        low = mid;
      else
        high = mid;
    }
    return ieee::from_bits<f64>(high);
  }

  constexpr bool
  valid_degrees(f64 degrees) noexcept
  {
    return degrees >= 1 && degrees <= 1e10;
  }

  }      // namespace detail

  constexpr f64 chi_square_density(f64 x, f64 degrees) noexcept
  {
    if ( !detail::valid_degrees(degrees) || !(x >= 0) ) return ieee::qnan_v<f64>();
    if ( !x ) return degrees < 2 ? ieee::inf_v<f64>(0) : degrees == 2 ? .5 : 0;
    if ( ieee::is_inf(x) ) return 0;
    if ( degrees == 2 ) return .5 * mk::exp_ns::exp<f64>(-.5 * x);
    if ( x * .5 == 0 ) {
      const auto a = degrees * .5;
      const auto log_gamma = (a - .5) * mk::log_ns::log<f64>(a) - a + detail::log_sqrt_two_pi + detail::gamma_residual(a);
      return mk::exp_ns::exp<f64>((a - 1) * mk::log_ns::log<f64>(x) - a * 0x1.62e42fefa39efp-1 - log_gamma);
    }
    return mk::exp_ns::exp<f64>(detail::gamma_factor(.5 * degrees, .5 * x) - mk::log_ns::log<f64>(x));
  }

  constexpr f64 chi_square_cumulative(f64 x, f64 degrees) noexcept
  {
    if ( !detail::valid_degrees(degrees) || !(x >= 0) ) return ieee::qnan_v<f64>();
    if ( degrees == 1 && x > 0 && x * .5 == 0 ) return mk::special::erf<f64>(mk::pow_ns::sqrt<f64>(x) * detail::inverse_sqrt_two);
    return detail::gamma_probability(.5 * degrees, .5 * x, false);
  }

  constexpr f64 chi_square_survival(f64 x, f64 degrees) noexcept
  {
    if ( !detail::valid_degrees(degrees) || !(x >= 0) ) return ieee::qnan_v<f64>();
    return detail::gamma_probability(.5 * degrees, .5 * x, true);
  }

  constexpr f64 chi_square_quantile(f64 probability, f64 degrees) noexcept
  {
    if ( !detail::valid_degrees(degrees) || !(probability >= 0 && probability <= 1) ) return ieee::qnan_v<f64>();
    if ( probability == 0 || probability == 1 ) return probability ? ieee::inf_v<f64>(0) : 0;
    if ( degrees == 2 ) return -2 * mk::log_ns::log1p<f64>(-probability);
    return detail::positive_quantile(probability, 2 * degrees + 4096, [degrees](f64 x, bool upper) {
      return upper ? chi_square_survival(x, degrees) : chi_square_cumulative(x, degrees);
    });
  }

  constexpr f64 chi_square_inverse_survival(f64 probability, f64 degrees) noexcept
  {
    if ( !detail::valid_degrees(degrees) || !(probability >= 0 && probability <= 1) ) return ieee::qnan_v<f64>();
    if ( probability == 0 || probability == 1 ) return probability ? 0 : ieee::inf_v<f64>(0);
    if ( degrees == 2 ) return -2 * mk::log_ns::log<f64>(probability);
    return detail::positive_quantile(
        probability, 2 * degrees + 4096,
        [degrees](f64 x, bool upper) { return upper ? chi_square_survival(x, degrees) : chi_square_cumulative(x, degrees); }, true);
  }

  // Omitted pairs do not contribute to the statistic. Dimensions and degrees
  // of freedom belong to the full input rectangle.
  constexpr f64 chi_square_test(raw_slice<const f64> observed, raw_slice<const f64> expected, usize columns, usize omitted = 0) noexcept
  {
    if ( !columns || !observed.ptr || !expected.ptr || observed.len != expected.len || !observed.len || omitted > ~usize{} - observed.len )
      return ieee::qnan_v<f64>();
    const auto cells = observed.len + omitted;
    if ( cells < 2 || cells % columns ) return ieee::qnan_v<f64>();
    const auto rows = cells / columns;
    const auto degrees = rows == 1 || columns == 1 ? cells - 1 : (rows - 1) * (columns - 1);
    detail::compensated_sum<f64> squares;
    bool infinite = false;
    for ( usize i = 0; i < observed.len; ++i ) {
      const auto actual = observed[i], model = expected[i];
      if ( !(actual >= 0) || !(model > 0) || !ieee::is_finite(actual) || !ieee::is_finite(model) ) return ieee::qnan_v<f64>();
      const auto residual = (actual - model) / mk::pow_ns::sqrt<f64>(model);
      if ( !infinite ) {
        squares.add(residual * residual);
        infinite = !ieee::is_finite(squares.sum);
      }
    }
    return infinite ? 0 : chi_square_survival(squares.total(), f64(degrees));
  }

}      // namespace micron::math::statistics
__micron_math_precise_end
