//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "continuous_distributions.hpp"

#include "__precision.hpp"

__micron_math_precise_begin namespace micron::math::statistics
{

  namespace detail
  {

  // Integral degrees give either integer or half-integer beta parameters.
  // Tabulate the latter with the odd log series used by factorial_correction.
  // At a = 1/2 the series ratio is 1/4, the largest in the table.
  constexpr f64
  beta_residual(f64 a) noexcept
  {
    if ( a >= 16 ) return stirling_error(a);
    const u32 index = u32(a);
    if ( a == index ) return factorial_correction(index);
    if ( a != index + .5 ) return gamma_residual(a);

    struct corrections {
      f64 values[16]{};
    };

    static constexpr auto half = [] consteval {
      corrections result{};
      f64 next = stirling_error(16.5);
      for ( u32 i = 16; i; --i ) {
        const f64 z = 1. / (4 * i * i);
        f64 difference = 0;
        for ( u32 j = 32; j; --j ) difference = z * (1. / (2 * j + 1) + difference);
        next += difference;
        result.values[i - 1] = next;
      }
      return result;
    }();
    return half.values[index];
  }

  constexpr f64
  beta_scale(f64 a, f64 b) noexcept
  {
    return .5 * mk::log_ns::log<f64>(a * b / (a + b)) - log_sqrt_two_pi + beta_residual(a + b) - beta_residual(a) - beta_residual(b);
  }

  constexpr f64
  log_beta(f64 a, f64 b) noexcept
  {
    return -a * mk::log_ns::log1p<f64>(b / a) - b * mk::log_ns::log1p<f64>(a / b) - beta_scale(a, b);
  }

  // x and y are complementary. Construct both from the odds instead of
  // subtracting the smaller one from a value already rounded to one.
  struct beta_point {
    f64 x, y;

    constexpr f64
    log_weight(f64 a, f64 b, f64 scale) const noexcept
    {
      return scale - deviance(a, (a + b) * x) - deviance(b, (a + b) * y);
    }
  };

  constexpr beta_point
  ratio_point(f64 odds) noexcept
  {
    if ( odds <= 1 ) return { odds / (1 + odds), 1 / (1 + odds) };
    const auto inverse = 1 / odds;
    return { 1 / (1 + inverse), inverse / (1 + inverse) };
  }

  // DLMF 8.17.22-23. Compute the continued fraction in pairs, on the side
  // selected by the convergence threshold. Avoid cancellation in 1+d1.
  constexpr f64
  beta_probability(beta_point input, f64 a, f64 b, bool upper, f64 scale) noexcept
  {
    if ( !input.x || !input.y ) return upper ? input.y : input.x;
    if ( a == b && input.x == input.y ) return .5;
    if ( input.x * (b + 1) > input.y * (a + 1) ) {
      input = { input.y, input.x };
      const f64 former = a;
      a = b;
      b = former;
      upper = !upper;
    }
    const auto [x, y] = input;
    if ( b == 1 || a == 1 ) {
      const f64 base = b == 1 ? x : y, other = b == 1 ? y : x;
      const auto logarithm = base < .5 ? mk::log_ns::log<f64>(base) : -mk::log_ns::log1p<f64>(other / base);
      const auto exponent = (b == 1 ? a : b) * logarithm;
      return upper == (b == 1) ? -mk::exp_ns::expm1<f64>(exponent) : mk::exp_ns::exp<f64>(exponent);
    }
    const auto weight = input.log_weight(a, b, scale);
    if ( weight < -800 ) return upper ? 1 : 0;
    f64 c = 1, d = (a + 1) / (1 + (a * y - b * x)), fraction = d;
    const auto term = [&](f64 numerator) {
      d = 1 / (1 + numerator * d);
      c = 1 + numerator / c;
      const auto change = c * d;
      fraction *= change;
      return change;
    };
    for ( unsigned i = 1; i <= 65536; ++i ) {
      const auto twice = a + 2 * i;
      const auto even = term(i * (b - i) * x / ((twice - 1) * twice));
      const auto odd = term(-(a + i) * (a + b + i) * x / (twice * (twice + 1)));
      if ( mk::manip::fabs(even - 1) < 0x1p-50 && mk::manip::fabs(odd - 1) < 0x1p-50 ) {
        const auto p = mk::exp_ns::exp<f64>(weight + positive_log_ratio(fraction, a));
        return bounded_probability(upper ? 1 - p : p);
      }
    }
    return ieee::qnan_v<f64>();
  }

  constexpr f64
  student_probability(f64 t, f64 degrees, bool outside, f64 scale) noexcept
  {
    if ( degrees == 1 ) {
      constexpr f64 two_over_pi = 0x1.45f306dc9c883p-1;
      if ( !t ) return outside ? 1 : 0;
      return two_over_pi * mk::trig::atan<f64>(outside ? 1 / t : t);
    }
    if ( !t || ieee::is_inf(t) ) return bool(t) == outside ? 0 : 1;
    if ( degrees == 2 ) {
      // Rationalize the outer probability before squaring can overflow.
      if ( t > 1 ) {
        const auto inv = 1 / t;
        const auto root = mk::pow_ns::sqrt<f64>(1 + 2 * inv * inv);
        return outside ? (2 * inv * inv) / (root * (1 + root)) : 1 / root;
      }
      const auto central = t / mk::pow_ns::sqrt<f64>(2 + t * t);
      return outside ? 1 - central : central;
    }
    const auto odds = t * (t / degrees);
    if ( !ieee::is_finite(odds) || odds > 0x1p1022 ) {
      if ( !outside ) return 1;
      // With odds above 2^1022 the tail is below half the smallest
      // subnormal when degrees exceed 17/8.
      if ( degrees > 2.125 ) return 0;
      const auto a = .5 * degrees;
      return mk::exp_ns::exp<f64>(a * (mk::log_ns::log<f64>(degrees) - 2 * mk::log_ns::log<f64>(t)) - mk::log_ns::log<f64>(a)
                                  - log_beta(a, .5));
    }
    return beta_probability(ratio_point(odds), .5, degrees * .5, outside, scale);
  }

  constexpr f64
  student_cutoff(f64 probability, f64 degrees) noexcept
  {
    if ( !probability ) return ieee::inf_v<f64>(0);
    if ( probability == 1 ) return 0;
    if ( degrees == 2 ) return (1 - probability) * mk::pow_ns::sqrt<f64>(2 / (2 - probability)) / mk::pow_ns::sqrt<f64>(probability);
    const auto scale = degrees == 1 ? 0 : beta_scale(.5, degrees * .5);
    return positive_quantile(
        probability, ieee::inf_v<f64>(0), [degrees, scale](f64 x, bool upper) { return student_probability(x, degrees, upper, scale); },
        true);
  }

  constexpr beta_point
  f_point(f64 x, f64 numerator, f64 denominator) noexcept
  {
    const auto ratio = numerator / denominator;
    if ( x <= 1 ) return ratio_point(x * ratio);
    const auto inverse = ratio_point((denominator / numerator) / x);
    return { inverse.y, inverse.x };
  }

  constexpr f64
  f_probability(f64 x, f64 numerator, f64 denominator, bool upper, f64 scale) noexcept
  {
    const auto point = f_point(x, numerator, denominator);
    if ( x > 0 && point.x < 0x1p-1022 ) {
      if ( upper ) return 1;
      const auto a = numerator * .5;
      const auto log_tail = a * (mk::log_ns::log<f64>(x) + positive_log_ratio(numerator, denominator)) - mk::log_ns::log<f64>(a)
                            - log_beta(a, denominator * .5);
      return mk::exp_ns::exp<f64>(log_tail);
    }
    return beta_probability(point, numerator * .5, denominator * .5, upper, scale);
  }

  constexpr f64
  f_cutoff(f64 probability, f64 numerator, f64 denominator, bool survival) noexcept
  {
    if ( !(probability >= 0 && probability <= 1) || !valid_degrees(numerator) || !valid_degrees(denominator) ) return ieee::qnan_v<f64>();
    if ( probability == 0 || probability == 1 ) return bool(probability) == survival ? 0 : ieee::inf_v<f64>(0);
    if ( numerator == 2 && denominator == 2 ) return survival ? (1 - probability) / probability : probability / (1 - probability);
    const auto scale = numerator == 2 || denominator == 2 ? 0 : beta_scale(.5 * numerator, .5 * denominator);
    return positive_quantile(
        probability, ieee::inf_v<f64>(0),
        [numerator, denominator, scale](f64 x, bool upper) { return f_probability(x, numerator, denominator, upper, scale); }, survival);
  }

  }      // namespace detail

  constexpr f64 student_density(f64 t, f64 degrees) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !detail::valid_degrees(degrees) || ieee::is_nan(t) ) return ieee::qnan_v<f64>();
    const auto magnitude = mk::manip::fabs(t);
    const auto log_scale = -.5 * mk::log_ns::log<f64>(degrees) - detail::log_beta(.5, .5 * degrees);
    const auto square = magnitude * (magnitude / degrees);
    const auto logarithm
        = ieee::is_inf(square) ? 2 * mk::log_ns::log<f64>(magnitude) - mk::log_ns::log<f64>(degrees) : mk::log_ns::log1p<f64>(square);
    return mk::exp_ns::exp<f64>(log_scale - .5 * (degrees + 1) * logarithm);
  }

  constexpr f64 student_two_tailed(f64 t, f64 degrees) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !detail::valid_degrees(degrees) || !(t >= 0) ) return ieee::qnan_v<f64>();
    const auto scale = degrees == 1 || degrees == 2 ? 0 : detail::beta_scale(.5, degrees * .5);
    return detail::student_probability(t, degrees, true, scale);
  }

  constexpr f64 student_cumulative(f64 t, f64 degrees) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    const auto tail = .5 * student_two_tailed(mk::manip::fabs(t), degrees);
    return t > 0 ? 1 - tail : tail;
  }

  constexpr f64 student_quantile(f64 probability, f64 degrees) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !(probability >= 0 && probability <= 1) || !detail::valid_degrees(degrees) ) return ieee::qnan_v<f64>();
    if ( probability == .5 ) return 0;
    return probability < .5 ? -detail::student_cutoff(2 * probability, degrees) : detail::student_cutoff(2 * (1 - probability), degrees);
  }

  constexpr f64 student_two_tailed_quantile(f64 probability, f64 degrees) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !(probability >= 0 && probability <= 1) || !detail::valid_degrees(degrees) ) return ieee::qnan_v<f64>();
    return detail::student_cutoff(probability, degrees);
  }

  constexpr f64 f_density(f64 x, f64 numerator, f64 denominator) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !(x >= 0) || !detail::valid_degrees(numerator) || !detail::valid_degrees(denominator) ) return ieee::qnan_v<f64>();
    if ( x == 0 ) return numerator < 2 ? ieee::inf_v<f64>(0) : numerator == 2 ? 1 : 0;
    if ( ieee::is_inf(x) ) return 0;
    const auto point = detail::f_point(x, numerator, denominator);
    if ( point.x < 0x1p-1022 ) {
      const auto log_scale
          = .5 * numerator * detail::positive_log_ratio(numerator, denominator) - detail::log_beta(.5 * numerator, .5 * denominator);
      return mk::exp_ns::exp<f64>(log_scale + (.5 * numerator - 1) * mk::log_ns::log<f64>(x));
    }
    return mk::exp_ns::exp<f64>(point.log_weight(numerator * .5, denominator * .5, detail::beta_scale(.5 * numerator, .5 * denominator))
                                - mk::log_ns::log<f64>(x));
  }

  constexpr f64 f_cumulative(f64 x, f64 numerator, f64 denominator) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !(x >= 0) || !detail::valid_degrees(numerator) || !detail::valid_degrees(denominator) ) return ieee::qnan_v<f64>();
    const auto scale = numerator == 2 || denominator == 2 ? 0 : detail::beta_scale(.5 * numerator, .5 * denominator);
    return detail::f_probability(x, numerator, denominator, false, scale);
  }

  constexpr f64 f_survival(f64 x, f64 numerator, f64 denominator) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !(x >= 0) || !detail::valid_degrees(numerator) || !detail::valid_degrees(denominator) ) return ieee::qnan_v<f64>();
    const auto scale = numerator == 2 || denominator == 2 ? 0 : detail::beta_scale(.5 * numerator, .5 * denominator);
    return detail::f_probability(x, numerator, denominator, true, scale);
  }

  constexpr f64 f_quantile(f64 probability, f64 numerator, f64 denominator) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return detail::f_cutoff(probability, numerator, denominator, false);
  }

  constexpr f64 f_inverse_survival(f64 probability, f64 numerator, f64 denominator) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return detail::f_cutoff(probability, numerator, denominator, true);
  }

  namespace detail
  {

  struct test_sample {
    int exponent;
    f64 mean, variance, origin = 0, offset = 0;
  };

  // Compute centered moments in power-of-two units. Scaling before summing
  // keeps the variance ratio finite when both unscaled variances overflow.
  template<typename Read>
  constexpr test_sample
  test_moments(usize count, const Read &read) noexcept
  {
    f64 largest = 0;
    for ( usize i = 0; i < count; ++i ) {
      const auto item = mk::manip::fabs(read(i));
      if ( !ieee::is_finite(item) ) return { 0, 0, ieee::qnan_v<f64>() };
      if ( item > largest ) largest = item;
    }
    const int exponent = largest ? mkbits::manip::ilogb(largest) : 0;
    const sample_scale<f64> scale(exponent);
    const auto origin = scale(read(0));
    compensated_sum<f64> sum, centered, squares;
    for ( usize i = 0; i < count; ++i ) {
      const auto item = scale(read(i));
      sum.add(item);
      centered.add(item - origin);
    }
    const auto offset = centered.total() / f64(count);
    for ( usize i = 0; i < count; ++i ) {
      const auto difference = (scale(read(i)) - origin) - offset;
      squares.add(difference * difference);
    }
    return { exponent, sum.total() / f64(count), squares.total() / f64(count - 1), origin, offset };
  }

  template<__impl::binary_real F>
  constexpr test_sample
  test_moments(raw_slice<const F> values) noexcept
  {
    return test_moments(values.len, [&](usize i) { return f64(values[i]); });
  }

  }      // namespace detail

  enum class student_samples : u8 { paired = 1, equal_variance, unequal_variance };

  namespace detail
  {
  template<__impl::binary_real X, __impl::binary_real Y>
  constexpr f64
  student_test_impl(raw_slice<const X> first, raw_slice<const Y> second, u32 tails, student_samples type) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    const auto invalid = ieee::qnan_v<f64>();
    if ( !first.ptr || !second.ptr || first.len < 2 || second.len < 2 || !tails || tails > 2 ) return invalid;
    const auto m = f64(first.len), n = f64(second.len);
    f64 degrees = 0, difference = 0, variance = 0;
    if ( type == student_samples::paired ) {
      if ( first.len != second.len ) return invalid;
      bool halve = false;
      for ( usize i = 0; i < first.len; ++i )
        if ( !ieee::is_finite(f64(first[i]) - f64(second[i])) ) {
          halve = true;
          break;
        }
      const auto pairs = detail::test_moments(
          first.len, [&](usize i) { return halve ? f64(.5) * f64(first[i]) - f64(.5) * f64(second[i]) : f64(first[i]) - f64(second[i]); });
      degrees = m - 1;
      difference = pairs.mean;
      variance = pairs.variance / m;
    } else {
      const auto a = detail::test_moments(first), b = detail::test_moments(second);
      // A flat zero sample has no natural exponent. Let the nonzero
      // sample choose the units even when it is entirely subnormal.
      const auto common = !a.variance && !a.mean    ? b.exponent
                          : !b.variance && !b.mean  ? a.exponent
                          : a.exponent > b.exponent ? a.exponent
                                                    : b.exponent;
      const auto scale_a = a.exponent - common, scale_b = b.exponent - common;
      const auto delta = [&](f64 x, f64 y) { return mkbits::manip::scalbn(x, scale_a) - mkbits::manip::scalbn(y, scale_b); };
      difference = delta(a.mean, b.mean);
      if ( mk::manip::fabs(difference) < .25 && mk::manip::fabs(a.offset) < .25 && mk::manip::fabs(b.offset) < .25 )
        difference = delta(a.origin, b.origin) + delta(a.offset, b.offset);
      const auto va = mkbits::manip::scalbn(a.variance, 2 * scale_a), vb = mkbits::manip::scalbn(b.variance, 2 * scale_b);
      if ( type == student_samples::equal_variance ) {
        degrees = m + n - 2;
        variance = ((m - 1) * va + (n - 1) * vb) / degrees * (1 / m + 1 / n);
      } else if ( type == student_samples::unequal_variance ) {
        variance = va / m + vb / n;
        if ( !(variance > 0) ) return invalid;
        const auto left = (va / m) / variance, right = (vb / n) / variance;
        degrees = 1 / (left * left / (m - 1) + right * right / (n - 1));
      } else
        return invalid;
    }
    if ( !(variance > 0) ) return invalid;
    const auto t = mk::manip::fabs(difference) / mk::pow_ns::sqrt<f64>(variance);
    return student_two_tailed(t, degrees) * (.5 * tails);
  }

  template<__impl::binary_real X, __impl::binary_real Y>
  constexpr f64
  f_test_impl(raw_slice<const X> first, raw_slice<const Y> second) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !first.ptr || !second.ptr || first.len < 2 || second.len < 2 ) return ieee::qnan_v<f64>();
    const auto a = detail::test_moments(first), b = detail::test_moments(second);
    if ( !(a.variance > 0 && b.variance > 0) ) return ieee::qnan_v<f64>();
    // Form the smaller ratio directly, avoiding overflow before a small
    // but representable survival probability can be evaluated.
    const int shift = 2 * (a.exponent - b.exponent);
    const bool swap = mkbits::manip::scalbn(a.variance, shift) > b.variance;
    const auto ratio
        = swap ? mkbits::manip::scalbn(b.variance / a.variance, -shift) : mkbits::manip::scalbn(a.variance / b.variance, shift);
    const auto m = f64((swap ? second.len : first.len) - 1), n = f64((swap ? first.len : second.len) - 1);
    if ( m == 1 && ratio < 0x1p-1022 ) {
      const auto log_ratio = detail::positive_log_ratio(a.variance, b.variance) + shift * 0x1.62e42fefa39efp-1;
      return 4 * mk::exp_ns::exp<f64>(.5 * ((swap ? -log_ratio : log_ratio) - mk::log_ns::log<f64>(n)) - detail::log_beta(.5, .5 * n));
    }
    const auto p = f_cumulative(ratio, m, n);
    return 2 * (p <= .5 ? p : f_survival(ratio, m, n));
  }

  }      // namespace detail

  constexpr f64 student_test(raw_slice<const f64> first, raw_slice<const f64> second, u32 tails, student_samples type) noexcept
  {
    return detail::student_test_impl(first, second, tails, type);
  }

  constexpr f64 f_test(raw_slice<const f64> first, raw_slice<const f64> second) noexcept { return detail::f_test_impl(first, second); }

  template<__impl::real_sample X, __impl::real_sample Y>
  [[nodiscard]] constexpr f64 student_test(const X &first, const Y &second, u32 tails, student_samples type) noexcept
  {
    return detail::student_test_impl<typename X::value_type, typename Y::value_type>({ first.cbegin(), first.size() },
                                                                                     { second.cbegin(), second.size() }, tails, type);
  }

  template<__impl::real_sample X, __impl::real_sample Y> [[nodiscard]] constexpr f64 f_test(const X &first, const Y &second) noexcept
  {
    return detail::f_test_impl<typename X::value_type, typename Y::value_type>({ first.cbegin(), first.size() },
                                                                               { second.cbegin(), second.size() });
  }

}      // namespace micron::math::statistics

__micron_math_precise_end
