//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "distributions.hpp"
#include "statistics.hpp"

#include "__precision.hpp"

__micron_math_precise_begin namespace micron::math::statistics
{

  namespace detail
  {
  template<__impl::binary_real F>
  constexpr f64
  scaled_sample_deviation(raw_slice<const F> values, int exponent) noexcept
  {
    const sample_scale<f64> scale(exponent);
    const f64 origin = scale(values[0]);
    compensated_sum<f64> offsets;
    for ( const f64 value : values ) offsets.add(scale(value) - origin);
    const f64 mean_offset = offsets.total() / f64(values.len);
    compensated_sum<f64> squares;
    for ( const f64 value : values ) {
      const f64 delta = (scale(value) - origin) - mean_offset;
      squares.add(delta * delta);
    }
    return mk::pow_ns::sqrt<f64>(squares.total() / f64(values.len - 1));
  }

  template<__impl::binary_real F>
  constexpr f64
  z_test_tail(raw_slice<const F> values, f64 expected, f64 deviation, bool known_deviation) noexcept
  {
    if ( !values.ptr || values.len < (known_deviation ? 1u : 2u) || !ieee::is_finite(expected) ) return ieee::qnan_v<f64>();
    f64 largest = 0;
    for ( const f64 value : values ) {
      if ( !ieee::is_finite(value) ) return ieee::qnan_v<f64>();
      const f64 magnitude = mkbits::manip::fabs(value);
      if ( magnitude > largest ) largest = magnitude;
    }
    const int data_exponent = largest > 0 ? mkbits::manip::ilogb(largest) : expected != 0 ? mkbits::manip::ilogb(expected) : 0;
    const int target_exponent = expected != 0 ? mkbits::manip::ilogb(expected) : data_exponent;
    const int exponent = target_exponent > data_exponent ? target_exponent : data_exponent;
    const sample_scale<f64> scale(exponent);
    const f64 target = scale(expected);
    compensated_sum<f64> differences;
    for ( const f64 value : values ) {
      const f64 sample = scale(value);
      const f64 difference = sample - target;
      // Error-free difference in scaled units, including a target much smaller than a sample.
      const f64 recovered_target = sample - difference;
      differences.add(difference);
      differences.add((sample - (difference + recovered_target)) + (recovered_target - target));
    }
    const int deviation_exponent = known_deviation ? mkbits::manip::ilogb(deviation) : data_exponent;
    const f64 scaled_deviation
        = known_deviation ? mkbits::manip::scalbn(deviation, -deviation_exponent) : scaled_sample_deviation(values, data_exponent);
    if ( scaled_deviation == 0 ) return ieee::qnan_v<f64>();
    const f64 sum = differences.total();
    f64 scaled_sum = 0;
    if ( exponent > 0 && mkbits::manip::fabs(sum) < 0x1p-1022 ) {
      // When the large differences cancel, recover observations lost on scaling down.
      const f64 target_loss = expected - mkbits::manip::scalbn(target, exponent);
      compensated_sum<f64> restored;
      restored.add(mkbits::manip::scalbn(sum, exponent));
      for ( const f64 value : values ) {
        const f64 sample = scale(value);
        restored.add(value - mkbits::manip::scalbn(sample, exponent));
        restored.add(-target_loss);
      }
      scaled_sum = mkbits::manip::scalbn(restored.total(), -deviation_exponent);
    } else
      scaled_sum = mkbits::manip::scalbn(sum, exponent - deviation_exponent);
    return normal_cumulative(-scaled_sum / mk::pow_ns::sqrt<f64>(f64(values.len)) / scaled_deviation);
  }
  }      // namespace detail

  // Upper-tail probability for a one-sample z statistic with known or estimated deviation.
  [[nodiscard]] constexpr f64 z_test(raw_slice<const f64> observations, f64 expected, f64 deviation) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !ieee::is_finite(deviation) || !(deviation > 0) ) return ieee::qnan_v<f64>();
    return detail::z_test_tail(observations, expected, deviation, true);
  }

  [[nodiscard]] constexpr f64 z_test(raw_slice<const f64> observations, f64 expected) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return detail::z_test_tail(observations, expected, 0, false);
  }

  // Half the width of the two-sided normal confidence interval for a population mean.
  [[nodiscard]] constexpr f64 normal_confidence(f64 alpha, f64 deviation, u64 sample_size) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !(alpha > 0 && alpha < 1) || !ieee::is_finite(deviation) || !(deviation > 0) || !sample_size ) return ieee::qnan_v<f64>();
    const bool central = alpha >= 0.25;
    constexpr f64 log_two = 0x1.62e42fefa39efp-1;
    const f64 target = central ? 0.5 * (1 - alpha) : mk::log_ns::log<f64>(alpha) - log_two;
    const f64 critical = detail::normal_quantile_magnitude(target, central);
    return deviation * (critical / mk::pow_ns::sqrt<f64>(f64(sample_size)));
  }

  template<__impl::binary_real F>
  [[nodiscard]] constexpr F z_test(raw_slice<const F> observations, micron::__type_identity_t<F> expected) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(detail::z_test_tail(observations, expected, 0, false));
  }

  template<__impl::binary_real F>
  [[nodiscard]] constexpr F z_test(const F *first, const F *last, micron::__type_identity_t<F> expected) noexcept
  {
    return z_test<F>({ first, first == last ? 0 : usize(last - first) }, expected);
  }

  template<__impl::real_sample C> [[nodiscard]] constexpr auto z_test(const C &values, typename C::value_type expected) noexcept
  {
    return z_test<typename C::value_type>({ values.cbegin(), values.size() }, expected);
  }

  template<__impl::binary_real F>
  [[nodiscard]] constexpr F z_test(raw_slice<const F> observations, micron::__type_identity_t<F> expected,
                                   micron::__type_identity_t<F> deviation) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !ieee::is_finite(deviation) || !(deviation > 0) ) return ieee::qnan_v<F>();
    return F(detail::z_test_tail(observations, expected, deviation, true));
  }

  template<__impl::binary_real F>
  [[nodiscard]] constexpr F z_test(const F *first, const F *last, micron::__type_identity_t<F> expected,
                                   micron::__type_identity_t<F> deviation) noexcept
  {
    return z_test<F>({ first, first == last ? 0 : usize(last - first) }, expected, deviation);
  }

  template<__impl::real_sample C>
  [[nodiscard]] constexpr auto z_test(const C &values, typename C::value_type expected, typename C::value_type deviation) noexcept
  {
    return z_test<typename C::value_type>({ values.cbegin(), values.size() }, expected, deviation);
  }

  template<__impl::binary_real F, __impl::real_parameter A = F>
  [[nodiscard]] constexpr F normal_confidence(F alpha, A deviation, u64 sample_size) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(normal_confidence(f64(alpha), f64(deviation), sample_size));
  }

}      // namespace micron::math::statistics

__micron_math_precise_end
