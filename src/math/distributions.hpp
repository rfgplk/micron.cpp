//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "mk.hpp"

#include "__precision.hpp"

__micron_math_precise_begin namespace micron::math::statistics
{

  namespace detail
  {
  inline constexpr f64 inverse_sqrt_two = 0x1.6a09e667f3bcdp-1;
  inline constexpr f64 log_sqrt_two_pi = 0x1.d67f1c864beb5p-1;

  constexpr bool
  normal_parameters(f64 mean, f64 deviation) noexcept
  {
    return ieee::is_finite(mean) && ieee::is_finite(deviation) && deviation > 0;
  }

  constexpr f64
  normal_standardize(f64 x, f64 mean, f64 deviation) noexcept
  {
    const f64 delta = x - mean;
    return ieee::is_finite(delta) || !ieee::is_finite(x) ? delta / deviation : x / deviation - mean / deviation;
  }

  // The omitted term in the real erfc expansion bounds the error at z >= 12.
  // The expansion is taken after factoring out the normal density (DLMF 7.12.1).
  constexpr f64
  normal_log_survival(f64 z) noexcept
  {
    if ( z < 12 ) return mk::log_ns::log<f64>(0.5 * mk::special::erfc<f64>(z * inverse_sqrt_two));
    const f64 inverse_square = 1.0 / (z * z);
    f64 series = 1, term = 1;
    for ( int order = 1; order <= 32; ++order ) {
      term *= -f64(2 * order - 1) * inverse_square;
      series += term;
      if ( mk::manip::fabs(term) < 0x1p-54 ) break;
    }
    return (-0.5 * z) * z - log_sqrt_two_pi - mk::log_ns::log<f64>(z) + mk::log_ns::log<f64>(series);
  }

  // The target is the centered probability near one half or the log of the lower tail.
  constexpr f64
  normal_quantile_magnitude(f64 target, bool central) noexcept
  {
    f64 lower = 0, higher = central ? 4 * target : mk::pow_ns::sqrt<f64>(-2 * target);
    f64 z = central ? 2.5066282746310005024 * target : higher - (mk::log_ns::log<f64>(higher) + log_sqrt_two_pi) / higher;
    for ( int iteration = 0; iteration < 64; ++iteration ) {
      const f64 value = central ? 0.5 * mk::special::erf<f64>(z * inverse_sqrt_two) : normal_log_survival(z);
      if ( value == target ) return z;
      if ( central ? value < target : value > target )
        lower = z;
      else
        higher = z;
      const f64 log_pdf = (-0.5 * z) * z - log_sqrt_two_pi;
      const f64 step
          = central ? (value - target) * mk::exp_ns::exp<f64>(-log_pdf) : (target - value) * mk::exp_ns::exp<f64>(value - log_pdf);
      const f64 next = z - step;
      if ( next == z || mk::manip::fabs(step) <= 0x1p-52 * z ) return next;
      z = lower < next && next < higher ? next : 0.5 * (lower + higher);
      if ( z == lower || z == higher ) break;
    }
    return 0.5 * (lower + higher);
  }

  constexpr bool
  positive_parameter(f64 value) noexcept
  {
    return ieee::is_finite(value) && value > 0;
  }

  constexpr f64
  positive_log_ratio(f64 value, f64 scale) noexcept
  {
    if ( 0.5 * scale <= value && 0.5 * value <= scale ) return mk::log_ns::log1p<f64>((value - scale) / scale);
    const f64 ratio = value / scale;
    if ( ratio >= 0x1p-1022 && ieee::is_finite(ratio) ) return mk::log_ns::log<f64>(ratio);
    return mk::log_ns::log<f64>(value) - mk::log_ns::log<f64>(scale);
  }
  }      // namespace detail

  // Signed distance in units of the supplied standard deviation. Reuse
  // the normal distribution path for opposite-sign values near the limit.
  [[nodiscard]] constexpr f64 standardize(f64 x, f64 mean, f64 deviation) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !ieee::is_finite(x) || !detail::normal_parameters(mean, deviation) ) return ieee::qnan_v<f64>();
    return detail::normal_standardize(x, mean, deviation);
  }

  [[nodiscard]] constexpr f64 normal_density(f64 x, f64 mean = 0, f64 deviation = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( ieee::is_nan(x) ) return x;
    if ( !detail::normal_parameters(mean, deviation) ) return ieee::qnan_v<f64>();
    const f64 z = detail::normal_standardize(x, mean, deviation);
    return mk::exp_ns::exp<f64>((-0.5 * z) * z - detail::log_sqrt_two_pi - mk::log_ns::log<f64>(deviation));
  }

  [[nodiscard]] constexpr f64 normal_cumulative(f64 x, f64 mean = 0, f64 deviation = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( ieee::is_nan(x) ) return x;
    if ( !detail::normal_parameters(mean, deviation) ) return ieee::qnan_v<f64>();
    const f64 z = detail::normal_standardize(x, mean, deviation);
    if ( z < -32 ) return mk::exp_ns::exp<f64>(detail::normal_log_survival(-z));
    return 0.5 * mk::special::erfc<f64>(-z * detail::inverse_sqrt_two);
  }

  [[nodiscard]] constexpr f64 normal_quantile(f64 probability, f64 mean = 0, f64 deviation = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !detail::normal_parameters(mean, deviation) || !(probability >= 0 && probability <= 1) ) return ieee::qnan_v<f64>();
    if ( probability == 0 || probability == 1 ) return ieee::inf_v<f64>(probability == 0 ? 1 : 0);
    if ( probability == 0.5 ) return mean;
    const bool upper = probability > 0.5;
    const f64 tail = upper ? 1 - probability : probability;
    const bool central = tail >= 0.125;
    // The centered probability resolves adjacent values at one half. Logarithms
    // retain the information in the opposite extreme, including subnormal p.
    const f64 target = central ? 0.5 - tail : mk::log_ns::log<f64>(tail);
    const f64 z = (upper ? 1 : -1) * detail::normal_quantile_magnitude(target, central);
    const f64 shift = deviation * z;
    if ( ieee::is_finite(shift) ) return mean + shift;
    return 2 * (0.5 * mean + (0.5 * deviation) * z);
  }

  [[nodiscard]] constexpr f64 lognormal_density(f64 x, f64 mean = 0, f64 deviation = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( ieee::is_nan(x) ) return x;
    if ( !detail::normal_parameters(mean, deviation) ) return ieee::qnan_v<f64>();
    if ( x <= 0 || ieee::is_inf(x) ) return 0;
    const f64 logarithm = mk::log_ns::log<f64>(x);
    const f64 z = detail::normal_standardize(logarithm, mean, deviation);
    // Keep the Jacobian in log space even when the ordinary normal density underflows.
    const f64 normalization = logarithm + mk::log_ns::log<f64>(deviation);
    return mk::exp_ns::exp<f64>((-0.5 * z) * z - detail::log_sqrt_two_pi - normalization);
  }

  [[nodiscard]] constexpr f64 lognormal_cumulative(f64 x, f64 mean = 0, f64 deviation = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( ieee::is_nan(x) ) return x;
    if ( x <= 0 ) return detail::normal_parameters(mean, deviation) ? 0 : ieee::qnan_v<f64>();
    return normal_cumulative(mk::log_ns::log<f64>(x), mean, deviation);
  }

  [[nodiscard]] constexpr f64 lognormal_quantile(f64 probability, f64 mean = 0, f64 deviation = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return mk::exp_ns::exp<f64>(normal_quantile(probability, mean, deviation));
  }

  [[nodiscard]] constexpr f64 exponential_density(f64 x, f64 rate = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( ieee::is_nan(x) ) return x;
    if ( !detail::positive_parameter(rate) ) return ieee::qnan_v<f64>();
    if ( x < 0 || ieee::is_inf(x) ) return 0;
    const f64 exponent = rate * x;
    // Apply the rate in log space when the exponential alone can underflow.
    return exponent <= 700 ? rate * mk::exp_ns::exp<f64>(-exponent) : mk::exp_ns::exp<f64>(mk::log_ns::log<f64>(rate) - exponent);
  }

  [[nodiscard]] constexpr f64 exponential_cumulative(f64 x, f64 rate = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( ieee::is_nan(x) ) return x;
    if ( !detail::positive_parameter(rate) ) return ieee::qnan_v<f64>();
    if ( x <= 0 ) return 0;
    if ( ieee::is_inf(x) ) return 1;
    return -mk::exp_ns::expm1<f64>(-rate * x);
  }

  [[nodiscard]] constexpr f64 exponential_quantile(f64 probability, f64 rate = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !detail::positive_parameter(rate) || !(probability >= 0 && probability <= 1) ) return ieee::qnan_v<f64>();
    if ( probability == 0 ) return 0;
    if ( probability == 1 ) return ieee::inf_v<f64>(0);
    return -mk::log_ns::log1p<f64>(-probability) / rate;
  }

  [[nodiscard]] constexpr f64 weibull_density(f64 x, f64 shape = 1, f64 scale = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( ieee::is_nan(x) ) return x;
    if ( !detail::positive_parameter(shape) || !detail::positive_parameter(scale) ) return ieee::qnan_v<f64>();
    if ( x < 0 || ieee::is_inf(x) ) return 0;
    if ( x == 0 ) return shape == 1 ? 1 / scale : shape < 1 ? ieee::inf_v<f64>(0) : 0;
    const f64 logarithm = detail::positive_log_ratio(x, scale);
    const f64 power = mk::exp_ns::exp<f64>(shape * logarithm);
    if ( ieee::is_inf(power) ) return 0;
    const f64 normalization = mk::log_ns::log<f64>(shape) - mk::log_ns::log<f64>(scale);
    return mk::exp_ns::exp<f64>(normalization + (shape - 1) * logarithm - power);
  }

  [[nodiscard]] constexpr f64 weibull_cumulative(f64 x, f64 shape = 1, f64 scale = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( ieee::is_nan(x) ) return x;
    if ( !detail::positive_parameter(shape) || !detail::positive_parameter(scale) ) return ieee::qnan_v<f64>();
    if ( x <= 0 ) return 0;
    if ( ieee::is_inf(x) ) return 1;
    const f64 power = mk::exp_ns::exp<f64>(shape * detail::positive_log_ratio(x, scale));
    return -mk::exp_ns::expm1<f64>(-power);
  }

  [[nodiscard]] constexpr f64 weibull_quantile(f64 probability, f64 shape = 1, f64 scale = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !detail::positive_parameter(shape) || !detail::positive_parameter(scale) || !(probability >= 0 && probability <= 1) )
      return ieee::qnan_v<f64>();
    if ( probability == 0 ) return 0;
    if ( probability == 1 ) return ieee::inf_v<f64>(0);
    const f64 power = mk::log_ns::log<f64>(-mk::log_ns::log1p<f64>(-probability)) / shape;
    // The unscaled quantile may round to zero or infinity before multiplication.
    return mk::manip::fabs(power) <= 700 ? scale * mk::exp_ns::exp<f64>(power) : mk::exp_ns::exp<f64>(mk::log_ns::log<f64>(scale) + power);
  }

  template<__impl::binary_real F, __impl::real_parameter A = F, __impl::real_parameter B = F>
  [[nodiscard]] constexpr F standardize(F x, A mean, B deviation) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(standardize(f64(x), f64(mean), f64(deviation)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool standardize(const In &input, Out &output, typename Out::value_type mean,
                                           typename Out::value_type deviation) noexcept
  {
    using F = typename Out::value_type;
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    const auto count = input.size();
    if ( count > output.size() ) return false;
    const auto *src = input.cbegin();
    auto *dst = output.begin();
    if ( count && (!src || !dst) ) return false;
    const bool valid = detail::normal_parameters(mean, deviation);
    const auto convert = [&](F value) {
      return valid && ieee::is_finite(value) ? F(detail::normal_standardize(value, mean, deviation)) : ieee::qnan_v<F>();
    };
    // Write overlapping slices in the direction that preserves unread inputs.
    bool backwards = false;
    if consteval {
      for ( usize i = 1; i < count; ++i ) backwards |= src + i == dst;
    } else {
      backwards = reinterpret_cast<usize>(dst) - reinterpret_cast<usize>(src) < count * sizeof(F) && src != dst;
    }
    if ( backwards ) {
      for ( usize i = count; i-- > 0; ) dst[i] = convert(src[i]);
    } else {
      for ( usize i = 0; i < count; ++i ) dst[i] = convert(src[i]);
    }
    return true;
  }

  template<__impl::binary_real F, __impl::real_parameter A = F, __impl::real_parameter B = F>
  [[nodiscard]] constexpr F normal_density(F x, A mean = 0, B deviation = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(normal_density(f64(x), f64(mean), f64(deviation)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool normal_density(const In &input, Out &output, typename Out::value_type mean = 0,
                                              typename Out::value_type deviation = 1) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return normal_density(value, mean, deviation); });
  }

  template<__impl::binary_real F, __impl::real_parameter A = F, __impl::real_parameter B = F>
  [[nodiscard]] constexpr F normal_cumulative(F x, A mean = 0, B deviation = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(normal_cumulative(f64(x), f64(mean), f64(deviation)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool normal_cumulative(const In &input, Out &output, typename Out::value_type mean = 0,
                                                 typename Out::value_type deviation = 1) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return normal_cumulative(value, mean, deviation); });
  }

  template<__impl::binary_real F, __impl::real_parameter A = F, __impl::real_parameter B = F>
  [[nodiscard]] constexpr F normal_quantile(F probability, A mean = 0, B deviation = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(normal_quantile(f64(probability), f64(mean), f64(deviation)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool normal_quantile(const In &input, Out &output, typename Out::value_type mean = 0,
                                               typename Out::value_type deviation = 1) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return normal_quantile(value, mean, deviation); });
  }

  template<__impl::binary_real F, __impl::real_parameter A = F, __impl::real_parameter B = F>
  [[nodiscard]] constexpr F lognormal_density(F x, A mean = 0, B deviation = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(lognormal_density(f64(x), f64(mean), f64(deviation)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool lognormal_density(const In &input, Out &output, typename Out::value_type mean = 0,
                                                 typename Out::value_type deviation = 1) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return lognormal_density(value, mean, deviation); });
  }

  template<__impl::binary_real F, __impl::real_parameter A = F, __impl::real_parameter B = F>
  [[nodiscard]] constexpr F lognormal_cumulative(F x, A mean = 0, B deviation = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(lognormal_cumulative(f64(x), f64(mean), f64(deviation)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool lognormal_cumulative(const In &input, Out &output, typename Out::value_type mean = 0,
                                                    typename Out::value_type deviation = 1) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return lognormal_cumulative(value, mean, deviation); });
  }

  template<__impl::binary_real F, __impl::real_parameter A = F, __impl::real_parameter B = F>
  [[nodiscard]] constexpr F lognormal_quantile(F probability, A mean = 0, B deviation = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(lognormal_quantile(f64(probability), f64(mean), f64(deviation)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool lognormal_quantile(const In &input, Out &output, typename Out::value_type mean = 0,
                                                  typename Out::value_type deviation = 1) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return lognormal_quantile(value, mean, deviation); });
  }

  template<__impl::binary_real F, __impl::real_parameter A = F> [[nodiscard]] constexpr F exponential_density(F x, A rate = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(exponential_density(f64(x), f64(rate)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool exponential_density(const In &input, Out &output, typename Out::value_type rate = 1) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return exponential_density(value, rate); });
  }

  template<__impl::binary_real F, __impl::real_parameter A = F> [[nodiscard]] constexpr F exponential_cumulative(F x, A rate = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(exponential_cumulative(f64(x), f64(rate)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool exponential_cumulative(const In &input, Out &output, typename Out::value_type rate = 1) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return exponential_cumulative(value, rate); });
  }

  template<__impl::binary_real F, __impl::real_parameter A = F>
  [[nodiscard]] constexpr F exponential_quantile(F probability, A rate = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(exponential_quantile(f64(probability), f64(rate)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool exponential_quantile(const In &input, Out &output, typename Out::value_type rate = 1) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return exponential_quantile(value, rate); });
  }

  template<__impl::binary_real F, __impl::real_parameter A = F, __impl::real_parameter B = F>
  [[nodiscard]] constexpr F weibull_density(F x, A shape = 1, B scale = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(weibull_density(f64(x), f64(shape), f64(scale)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool weibull_density(const In &input, Out &output, typename Out::value_type shape = 1,
                                               typename Out::value_type scale = 1) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return weibull_density(value, shape, scale); });
  }

  template<__impl::binary_real F, __impl::real_parameter A = F, __impl::real_parameter B = F>
  [[nodiscard]] constexpr F weibull_cumulative(F x, A shape = 1, B scale = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(weibull_cumulative(f64(x), f64(shape), f64(scale)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool weibull_cumulative(const In &input, Out &output, typename Out::value_type shape = 1,
                                                  typename Out::value_type scale = 1) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return weibull_cumulative(value, shape, scale); });
  }

  template<__impl::binary_real F, __impl::real_parameter A = F, __impl::real_parameter B = F>
  [[nodiscard]] constexpr F weibull_quantile(F probability, A shape = 1, B scale = 1) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(weibull_quantile(f64(probability), f64(shape), f64(scale)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool weibull_quantile(const In &input, Out &output, typename Out::value_type shape = 1,
                                                typename Out::value_type scale = 1) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return weibull_quantile(value, shape, scale); });
  }

}      // namespace micron::math::statistics

__micron_math_precise_end
