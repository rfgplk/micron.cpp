//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "distributions.hpp"
#include "numeric.hpp"

#include "__precision.hpp"

__micron_math_precise_begin namespace micron::math::statistics
{

  namespace detail
  {

  // R(n) in log(n!) = (n+1/2)log(n) - n + log(sqrt(2 pi)) + R(n).
  // Below 16 the recurrence for R uses the odd log series at 1/(2n+1).
  // DLMF 5.11.1 and 4.6.10.
  constexpr f64
  stirling_error(f64 n) noexcept
  {
    const f64 inverse = 1 / n, z = inverse * inverse;
    f64 series = 1.0 / 156;
    series = -691.0 / 360360 + z * series;
    series = 1.0 / 1188 + z * series;
    series = -1.0 / 1680 + z * series;
    series = 1.0 / 1260 + z * series;
    series = -1.0 / 360 + z * series;
    return inverse * (1.0 / 12 + z * series);
  }

  constexpr f64
  factorial_correction(u64 n) noexcept
  {
    struct corrections {
      f64 values[16]{};
    };

    static constexpr auto small = [] consteval {
      corrections result{};
      f64 next = stirling_error(16);
      for ( u32 i = 15; i; --i ) {
        const f64 v = 1.0 / (2 * i + 1), z = v * v;
        f64 difference = 0;
        for ( u32 j = 20; j; --j ) difference = z * (1.0 / (2 * j + 1) + difference);
        next += difference;
        result.values[i] = next;
      }
      return result;
    }();
    return n < 16 ? small.values[n] : stirling_error(f64(n));
  }

  // Near the mode, evaluating x*log(x/mean) + mean - x directly cancels
  // nearly all significant digits. Expand the log about (x-mean)/(x+mean).
  constexpr f64
  deviance(f64 x, f64 mean) noexcept
  {
    const f64 delta = x - mean;
    if ( mk::manip::fabs(delta) > .25 * (x + mean) ) return x * positive_log_ratio(x, mean) - delta;
    const f64 v = delta / (x + mean);
    f64 result = delta * v, term = 2 * x * v;
    for ( u32 i = 3; i <= 33; i += 2 ) {
      term *= v * v;
      const f64 next = result + term / i;
      if ( next == result ) break;
      result = next;
    }
    return result;
  }

  constexpr f64
  poisson_log_mass(u64 k, f64 mean) noexcept
  {
    if ( !k ) return -mean;
    return -deviance(f64(k), mean) - factorial_correction(k) - log_sqrt_two_pi - .5 * mk::log_ns::log<f64>(f64(k));
  }

  constexpr f64
  binomial_log_mass(u32 k, u32 trials, f64 p) noexcept
  {
    if ( !k ) return trials * mk::log_ns::log1p<f64>(-p);
    if ( k == trials ) return trials * mk::log_ns::log<f64>(p);
    const u32 other = trials - k;
    const f64 correction = factorial_correction(trials) - factorial_correction(k) - factorial_correction(other);
    const f64 spread = log_sqrt_two_pi + .5 * mk::log_ns::log<f64>(f64(k) * other / trials);
    return correction - spread - deviance(k, trials * p) - deviance(other, trials * (1 - p));
  }

  // Sum outward from the boundary on the decreasing side of the mode.
  // Each successive ratio bounds all following ratios, so a geometric
  // tail bounds the omitted mass. Scale only once, after summation.
  template<typename Ratio>
  constexpr f64
  discrete_tail(f64 log_mass, const Ratio &ratio) noexcept
  {
    if ( log_mass < -800 ) return 0;
    f64 sum = 1, term = 1, lost = 0;
    for ( u32 i = 0; i < (1u << 20); ++i ) {
      const f64 r = ratio(i);
      term *= r;
      if ( term <= (1 - r) * sum * 0x1p-54 || !term )
        return log_mass < -680 ? mk::exp_ns::exp<f64>(log_mass + mk::log_ns::log<f64>(sum)) : mk::exp_ns::exp<f64>(log_mass) * sum;
      const f64 add = term - lost, next = sum + add;
      lost = (next - sum) - add;
      sum = next;
    }
    return ieee::qnan_v<f64>();
  }

  // Exact dyadic boundaries matter when a quantile is requested at a CDF jump.
  constexpr f64
  fair_binomial(u32 k, u32 trials, bool cumulative) noexcept
  {
    u64 coefficient = 1, total = 1;
    for ( u32 j = 1; j <= k; ++j ) {
      coefficient = coefficient * (trials - j + 1) / j;
      total += coefficient;
    }
    return f64(cumulative ? total : coefficient) / f64(u64{ 1 } << trials);
  }

  // A dyadic p with at most floor(53/n) fraction bits gives an exact
  // common denominator for every mass and CDF jump. The intermediate
  // before division by j needs at most six more bits.
  constexpr f64
  dyadic_binomial(u32 k, u32 trials, f64 p, bool cumulative, bool upper = false) noexcept
  {
    if ( trials > 53 || !trials ) return -1;
    if ( p == .5 ) return fair_binomial(upper ? trials - k - 1 : k, trials, cumulative);
    const u32 bits = 53 / trials;
    const u64 denominator = u64(1) << bits;
    const f64 scaled = p * f64(denominator);
    if ( scaled != f64(u64(scaled)) ) return -1;
    const u64 a = upper ? denominator - u64(scaled) : u64(scaled), b = denominator - a;
    if ( upper ) k = trials - k - 1;
    u64 term = 1;
    for ( u32 j = 0; j < trials; ++j ) term *= b;
    u64 total = term;
    for ( u32 j = 1; j <= k; ++j ) {
      term = (term / b) * a * (trials - j + 1) / j;
      total += term;
    }
    return f64(cumulative ? total : term) / f64(u64(1) << (trials * bits));
  }

  constexpr f64
  binomial_probability(u32 k, u32 trials, f64 p, bool upper) noexcept
  {
    if ( k >= trials || !p ) return upper ? 0 : 1;
    if ( p == 1 ) return upper ? 1 : 0;
    if ( const f64 exact = dyadic_binomial(k, trials, p, true, upper); exact >= 0 ) return exact;
    if ( p == .5 && k == trials - k - 1 ) return .5;
    const bool right = k >= trials * p;
    const u32 boundary = right ? k + 1 : k;
    const f64 mass = binomial_log_mass(boundary, trials, p);
    const f64 tail = discrete_tail(mass, [&](u32 i) {
      const u32 j = right ? boundary + i : boundary - i;
      if ( right ) return j == trials ? 0.0 : ((trials - j) * p) / ((j + 1) * (1 - p));
      return j == 0 ? 0.0 : (j * (1 - p)) / ((trials - j + 1) * p);
    });
    return right == upper ? tail : 1 - tail;
  }

  constexpr f64
  poisson_probability(u32 k, f64 mean, bool upper) noexcept
  {
    if ( !mean ) return upper ? 0 : 1;
    const bool right = k >= mean;
    const u64 boundary = u64(k) + u64(right);
    const f64 tail = discrete_tail(poisson_log_mass(boundary, mean),
                                   [&](u32 i) { return right ? mean / f64(boundary + i + 1) : f64(boundary - i) / mean; });
    return right == upper ? tail : 1 - tail;
  }

  template<typename Probability>
  constexpr f64
  discrete_quantile(f64 alpha, u32 limit, f64 mean, f64 variance, f64 skew_factor, const Probability &probability) noexcept
  {
    const bool upper = alpha > .5;
    const f64 target = upper ? 1 - alpha : alpha;
    u64 first = 0, end = u64(limit) + 1;
    // The skew-corrected normal approximation only chooses the first probe.
    // Expand in the indicated direction until actual CDF values bracket the jump.
    u64 probe = end / 2, stride = 0;
    if ( variance >= 4 && limit >= 64 && mean <= 0x1p32 ) {
      const f64 z = normal_quantile(alpha);
      const f64 estimate = mean + mk::pow_ns::sqrt<f64>(variance) * z + skew_factor * (z * z - 1) / 6;
      probe = estimate <= 0 ? 0 : estimate >= limit ? limit : u64(estimate + .5);
      stride = 1;
    }
    while ( first < end ) {
      const f64 value = probability(u32(probe), upper);
      if ( !ieee::is_finite(value) ) return value;
      const bool below = upper ? value > target : value < target;
      if ( below )
        first = probe + 1;
      else
        end = probe;
      if ( first == end ) break;
      if ( stride && (!first || end > limit) ) {
        const u64 step = stride < end - first ? stride : end - first;
        probe = below ? first + step - 1 : end - step;
        stride *= 2;
      } else
        probe = first + (end - first) / 2;
    }
    return first <= limit ? f64(first) : ieee::qnan_v<f64>();
  }

  }      // namespace detail

  [[nodiscard]] constexpr f64 binomial_mass(u32 successes, u32 trials, f64 probability) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !(probability >= 0 && probability <= 1) ) return ieee::qnan_v<f64>();
    if ( successes > trials ) return 0;
    if ( !probability || probability == 1 ) return successes == (probability ? trials : 0) ? 1 : 0;
    if ( !trials ) return 1;
    if ( const f64 exact = detail::dyadic_binomial(successes, trials, probability, false); exact >= 0 ) return exact;
    return mk::exp_ns::exp<f64>(detail::binomial_log_mass(successes, trials, probability));
  }

  [[nodiscard]] constexpr f64 binomial_cumulative(u32 successes, u32 trials, f64 probability) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !(probability >= 0 && probability <= 1) ) return ieee::qnan_v<f64>();
    return detail::binomial_probability(successes, trials, probability, false);
  }

  [[nodiscard]] constexpr f64 binomial_quantile(f64 alpha, u32 trials, f64 probability) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !(alpha >= 0 && alpha <= 1 && probability >= 0 && probability <= 1) ) return ieee::qnan_v<f64>();
    if ( !alpha || !probability ) return 0;
    if ( alpha == 1 || probability == 1 ) return trials;
    const f64 mean = trials * probability;
    return detail::discrete_quantile(alpha, trials, mean, mean * (1 - probability), 1 - 2 * probability,
                                     [&](u32 k, bool upper) { return detail::binomial_probability(k, trials, probability, upper); });
  }

  // Sum each half of a closed interval outward from its largest mass.
  // A difference of rounded CDFs can lose all the probability in a narrow tail.
  [[nodiscard]] constexpr f64 binomial_interval(u32 trials, f64 probability, u32 first, u32 last) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( first > last || last > trials || !(probability >= 0 && probability <= 1) ) return ieee::qnan_v<f64>();
    if ( first == last ) return binomial_mass(first, trials, probability);
    if ( !first ) return detail::binomial_probability(last, trials, probability, false);
    if ( last == trials ) return detail::binomial_probability(first - 1, trials, probability, true);
    if ( probability == 0 || probability == 1 ) return 0;
    if ( trials <= 53 ) {
      const auto a = detail::dyadic_binomial(last, trials, probability, true);
      if ( a >= 0 ) return a - detail::dyadic_binomial(first - 1, trials, probability, true);
    }
    const u32 mode = u32((f64(trials) + 1) * probability);
    const u32 peak = mode < first ? first : mode > last ? last : mode;
    const auto left = detail::discrete_tail(detail::binomial_log_mass(peak, trials, probability), [&](u32 i) {
      const auto k = peak - i;
      return k == first ? 0.0 : k * (1 - probability) / ((trials - k + 1) * probability);
    });
    if ( peak == last ) return left;
    const auto right = detail::discrete_tail(detail::binomial_log_mass(peak + 1, trials, probability), [&](u32 i) {
      const auto k = peak + 1 + i;
      return k == last ? 0.0 : (trials - k) * probability / ((k + 1) * (1 - probability));
    });
    return left + right > 1 ? 1 : left + right;
  }

  // The terminal trial is a success. The preceding trials contain exactly
  // successes - 1 successes for a point mass, or at least that many by the
  // stopping trial for the cumulative event.
  [[nodiscard]] constexpr f64 negative_binomial_mass(u32 failures, u32 successes, f64 probability) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !successes || failures > ~u32(0) - successes ) return ieee::qnan_v<f64>();
    return probability * binomial_mass(successes - 1, failures + successes - 1, probability);
  }

  [[nodiscard]] constexpr f64 negative_binomial_cumulative(u32 failures, u32 successes, f64 probability) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !successes || failures > ~u32(0) - successes || !(probability >= 0 && probability <= 1) ) return ieee::qnan_v<f64>();
    return detail::binomial_probability(successes - 1, failures + successes, probability, true);
  }

  namespace detail
  {

  // Condition two independent binomial counts on a fixed sample size. At
  // p = draws / population the denominator is evaluated at its mean.
  constexpr f64
  hypergeometric_log_mass(u32 k, u32 draws, u32 marked, u32 population) noexcept
  {
    const auto p = f64(draws) / population;
    return binomial_log_mass(k, marked, p) + binomial_log_mass(draws - k, population - marked, p) - binomial_log_mass(draws, population, p);
  }

  constexpr f64
  hypergeometric_probability(u32 k, u32 draws, u32 marked, u32 population, bool cumulative) noexcept
  {
    if ( draws > population || marked > population ) return ieee::qnan_v<f64>();
    const auto unmarked = population - marked;
    const u32 low = draws > unmarked ? draws - unmarked : 0, high = draws < marked ? draws : marked;
    if ( k < low ) return 0;
    if ( k >= high && cumulative ) return 1;
    if ( k > high ) return 0;
    if ( low == high ) return 1;
    if ( population <= 53 ) {
      f64 total = 0;
      for ( u32 j = cumulative ? low : k; j <= k; ++j ) total += combinations(marked, j) * combinations(unmarked, draws - j);
      return total / combinations(population, draws);
    }
    if ( !cumulative ) return mk::exp_ns::exp<f64>(hypergeometric_log_mass(k, draws, marked, population));
    const bool upper = u64(k) * population >= u64(draws) * marked;
    const u32 boundary = k + upper;
    const auto tail = discrete_tail(hypergeometric_log_mass(boundary, draws, marked, population), [&](u32 i) {
      const auto j = upper ? boundary + i : boundary - i;
      const auto other = draws - j;
      if ( upper ) return j == high ? 0.0 : (f64(marked - j) * other) / ((j + 1) * f64(unmarked - other + 1));
      return j == low ? 0.0 : (f64(j) * (unmarked - other)) / ((marked - j + 1) * f64(other + 1));
    });
    return upper ? 1 - tail : tail;
  }

  }      // namespace detail

  [[nodiscard]] constexpr f64 hypergeometric_mass(u32 successes, u32 draws, u32 marked, u32 population) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return detail::hypergeometric_probability(successes, draws, marked, population, false);
  }

  [[nodiscard]] constexpr f64 hypergeometric_cumulative(u32 successes, u32 draws, u32 marked, u32 population) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return detail::hypergeometric_probability(successes, draws, marked, population, true);
  }

  [[nodiscard]] constexpr f64 poisson_mass(u32 events, f64 mean) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( mean < 0 || !ieee::is_finite(mean) ) return ieee::qnan_v<f64>();
    if ( !mean ) return events == 0 ? 1 : 0;
    return mk::exp_ns::exp<f64>(detail::poisson_log_mass(events, mean));
  }

  [[nodiscard]] constexpr f64 poisson_cumulative(u32 events, f64 mean) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( mean < 0 || !ieee::is_finite(mean) ) return ieee::qnan_v<f64>();
    return detail::poisson_probability(events, mean, false);
  }

  [[nodiscard]] constexpr f64 poisson_quantile(f64 alpha, f64 mean) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !(alpha >= 0 && alpha <= 1) || mean < 0 || !ieee::is_finite(mean) ) return ieee::qnan_v<f64>();
    if ( !alpha || !mean ) return 0;
    if ( alpha == 1 ) return ieee::inf_v<f64>(0);
    // For a Poisson variable P(X >= 2*mean + 64) < 2^-53 by the
    // exponential moment at log(2), beyond any binary64 alpha below one.
    const u32 high = mean < 0x1p30 ? u32(2 * mean) + 64 : ~u32{ 0 };
    return detail::discrete_quantile(alpha, high, mean, mean, 1,
                                     [&](u32 k, bool upper) { return detail::poisson_probability(k, mean, upper); });
  }

  template<__impl::binary_real F> [[nodiscard]] constexpr F binomial_mass(u32 successes, u32 trials, F probability) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(binomial_mass(successes, trials, f64(probability)));
  }

  template<__impl::contiguous_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, u32>
  [[nodiscard]] constexpr bool binomial_mass(const In &input, Out &output, u32 trials, typename Out::value_type probability) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return binomial_mass(value, trials, probability); });
  }

  template<__impl::binary_real F> [[nodiscard]] constexpr F binomial_cumulative(u32 successes, u32 trials, F probability) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(binomial_cumulative(successes, trials, f64(probability)));
  }

  template<__impl::contiguous_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, u32>
  [[nodiscard]] constexpr bool binomial_cumulative(const In &input, Out &output, u32 trials, typename Out::value_type probability) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return binomial_cumulative(value, trials, probability); });
  }

  template<__impl::binary_real F, __impl::real_parameter A = F>
  [[nodiscard]] constexpr F binomial_quantile(F alpha, u32 trials, A probability) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(binomial_quantile(f64(alpha), trials, f64(probability)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool binomial_quantile(const In &input, Out &output, u32 trials, typename Out::value_type probability) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return binomial_quantile(value, trials, probability); });
  }

  template<__impl::binary_real F> [[nodiscard]] constexpr F poisson_mass(u32 events, F mean) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(poisson_mass(events, f64(mean)));
  }

  template<__impl::contiguous_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, u32>
  [[nodiscard]] constexpr bool poisson_mass(const In &input, Out &output, typename Out::value_type mean) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return poisson_mass(value, mean); });
  }

  template<__impl::binary_real F> [[nodiscard]] constexpr F poisson_cumulative(u32 events, F mean) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(poisson_cumulative(events, f64(mean)));
  }

  template<__impl::contiguous_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, u32>
  [[nodiscard]] constexpr bool poisson_cumulative(const In &input, Out &output, typename Out::value_type mean) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return poisson_cumulative(value, mean); });
  }

  template<__impl::binary_real F, __impl::real_parameter A = F> [[nodiscard]] constexpr F poisson_quantile(F alpha, A mean) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    return F(poisson_quantile(f64(alpha), f64(mean)));
  }

  template<__impl::real_sample In, __impl::writable_sample Out>
    requires micron::same_as<typename In::value_type, typename Out::value_type>
  [[nodiscard]] constexpr bool poisson_quantile(const In &input, Out &output, typename Out::value_type mean) noexcept
  {
    return __impl::transform_sample(input, output, [=](auto value) { return poisson_quantile(value, mean); });
  }

}      // namespace micron::math::statistics

__micron_math_precise_end
