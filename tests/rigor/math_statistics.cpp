//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../../src/array.hpp"
#include "../../src/math.hpp"
#include "../../src/vector.hpp"
#include "../snowball/snowball.hpp"

namespace
{
namespace m = micron::math;
namespace st = m::statistics;
using sb::require_true;

template<class F>
void
containers()
{
  micron::array<F, 5> a{ 4, 1, 2, 2, 8 }, b{};
  micron::vector<F> v{ 4, 1, 2, 2, 8 };
  const auto &input = a;
  const auto &other = v;
  micron::array<F, 4> short_output{ 3, 3, 3, 3 };
  static_assert(micron::same_as<decltype(st::normal_cumulative(F(1))), F>);
  static_assert(micron::same_as<decltype(st::normal_cumulative(F(1), 0, 1)), F>);
  static_assert(micron::same_as<decltype(st::poisson_quantile(F(.5), 2)), F>);
  static_assert(micron::same_as<decltype(st::normal_confidence(F(.05), 2, 10)), F>);
  static_assert(micron::same_as<decltype(st::poisson_mass(4, F(2))), F>);
  static_assert(micron::same_as<decltype(st::z_test(input, 3)), F>);
  static_assert(micron::same_as<decltype(micron::round_decimal(F(1), 2)), F>);
  static_assert(st::normal_quantile<F>(F(.5)) == 0 && st::binomial_quantile<F>(F(.984375), 2, F(.125)) == 1);
  static_assert(m::round_decimal<F>(F(2.15), 1) == F(2.2));
  require_true(st::geometric_mean(input) == st::geometric_mean(other.cbegin(), other.cend()));
  require_true(st::harmonic_mean(other) == st::harmonic_mean<F>({ input.cbegin(), 5 }));
  require_true(st::rank(input, 2).average() == 3.5 && st::rank(other.cbegin(), other.cend(), 2, true).first() == 2);
  const auto fit = st::moments(input, other);
  const auto pair = st::moments(a.cbegin(), a.cend(), v.cbegin(), v.cend());
  require_true(fit.slope() == 1 && fit.intercept() == 0 && fit.regression_error(input, other) == 0);
  require_true(pair.covariance() == fit.covariance() && st::moments(input, short_output).count == 0);
  require_true(st::z_test(input, 2) == st::z_test<F>({ v.cbegin(), 5 }, 2));
  require_true(st::z_test(other, 2, 4) == st::z_test(input.cbegin(), input.cend(), 2, 4));
  require_true(st::normal_confidence<F>(F(.05), 2, 10) > 1);
  require_true(st::standardize(input, b, 2, 2) && b[0] == 1 && b[1] == F(-.5) && b[4] == 3);
  require_true(st::standardize(b, b, 1, 2) && b[0] == 0 && b[1] == F(-.75) && b[4] == 1);
  require_true(!st::standardize(input, short_output, 1, 2) && short_output[0] == 3 && short_output[3] == 3);
  require_true(!st::normal_density(a, short_output) && short_output[0] == 3 && short_output[3] == 3);
  require_true(!micron::round_decimal(v, short_output, 1) && short_output[1] == 3);
  require_true(st::normal_density(input, b, 2, 3));
  for ( usize i = 0; i < 5; ++i ) require_true(b[i] == st::normal_density<F>(a[i], 2, 3));
  require_true(st::normal_cumulative(input, b, 2, 3) && st::normal_quantile(b, b, 2, 3));
  for ( usize i = 0; i < 5; ++i ) require_true(m::fabs(F(b[i] - a[i])) < F(.00001));
  require_true(st::lognormal_density(other, b) && st::lognormal_cumulative(other, b) && st::lognormal_quantile(b, b));
  require_true(st::exponential_density(input, b) && st::exponential_cumulative(input, b) && st::exponential_quantile(b, b));
  require_true(st::weibull_density(input, b, 2, 5) && st::weibull_cumulative(input, b, 2, 5) && st::weibull_quantile(b, b, 2, 5));
  require_true(micron::round_decimal(b, b, 1));
  for ( usize i = 0; i < 5; ++i ) require_true(b[i] == a[i]);
  micron::array<u32, 5> counts{ 0, 1, 2, 3, 4 };
  require_true(st::poisson_mass(counts, b, 2) && b[1] == st::poisson_mass<F>(1, 2));
  require_true(st::poisson_cumulative(counts, b, 2) && b[3] == st::poisson_cumulative<F>(3, 2));
  require_true(st::poisson_quantile(b, v, 2));
  require_true(st::binomial_mass(counts, b, 4, F(.5)) && b[2] == F(.375));
  require_true(st::binomial_cumulative(counts, b, 4, F(.5)) && st::binomial_quantile(b, v, 4, F(.5)));
  for ( usize i = 0; i < 5; ++i ) require_true(v[i] == F(i));
  require_true(st::mode(a) == 2 && st::mode(a.begin(), a.end()) == 2 && a[0] == 1 && a[4] == 8);
  require_true(m::exclusive_quantile(a, F(.5)) == 2 && m::quantile(a, F(.75)) == 4);
  micron::vector<F> empty{};
  require_true(m::ieee::is_nan(st::geometric_mean(empty)) && m::ieee::is_nan(st::mode(empty)));
  require_true(st::moments(empty, empty).count == 0 && m::ieee::is_nan(st::z_test(empty, 0)));
  require_true(st::normal_density(empty, empty) && micron::round_decimal(empty, empty, 3));
}

template<class F>
void
central_statistics()
{
  constexpr F tolerance = sizeof(F) == 4 ? F(1e-5) : F(1e-13);
  const F tiny = sizeof(F) == 4 ? F(0x1p-149) : F(0x1p-1074);
  const F limit = micron::numeric_limits<F>::max();
  const F shift = sizeof(F) == 4 ? F(0x1p23) : F(0x1p52);
  const auto invalid = st::central_moments<F>({ nullptr, 3 });
  require_true(!invalid.count && m::ieee::is_nan(invalid.variance()) && m::ieee::is_nan(invalid.sum_squared_deviations()));
  require_true(!st::central_moments(&tiny, &tiny).count);
  const F malformed[]{ 1, 2, m::ieee::qnan_v<F>() };
  require_true(!st::central_moments(malformed, malformed + 3).count);
  const micron::array<F, 4> flat{ limit, limit, limit, limit };
  const auto constant = st::central_moments(flat);
  require_true(constant.count == 4 && constant.variance() == 0 && constant.mean_absolute_deviation() == 0);
  require_true(m::ieee::is_nan(constant.skewness()) && m::ieee::is_nan(constant.excess_kurtosis()));
  const F pair[]{ -limit, limit };
  const auto wide = st::central_moments(pair, pair + 2);
  require_true(wide.mean_absolute_deviation() == limit && wide.standard_deviation() == limit && !m::ieee::is_finite(wide.variance()));
  require_true(wide.skewness(false) == 0 && m::ieee::is_nan(wide.skewness()));
  const F narrow[]{ tiny, -tiny };
  require_true(m::ieee::to_bits(st::central_moments(narrow, narrow + 2).standard_deviation()) == 1);
  const F shifted[]{ shift, shift + 1, shift + 2, shift + 3 };
  const auto precise = st::central_moments(shifted, shifted + 4);
  require_true(precise.variance() == F(1.25) && precise.skewness() == 0 && m::fabs(precise.excess_kurtosis() + F(1.2)) < tolerance);
  for ( int direction = -1; direction <= 1; direction += 2 ) {
    for ( usize outlier = 0; outlier < 4; ++outlier ) {
      F values[4]{ 1, 1, 1, 1 };
      values[outlier] += F(direction * 4);
      const auto result = st::central_moments(values, values + 4);
      require_true(result.mean_absolute_deviation() == F(1.5) && result.sum_squared_deviations() == 12);
      require_true(result.variance() == 3 && result.variance(true) == 4 && result.standard_deviation(true) == 2);
      require_true(m::fabs(result.skewness() - F(direction * 2)) < tolerance && m::fabs(result.excess_kurtosis() - 4) < tolerance);
      require_true(m::fabs(result.skewness(false) - F(direction) * F(1.1547005383792515)) < tolerance);
    }
  }
}

template<class F>
void
regressions()
{
  using U = typename m::ieee::traits<F>::uint_type;
  const F tiny = m::ieee::from_bits<F>(1);
  F points[]{ -tiny, m::ieee::from_bits<F>(3) };
  require_true(m::ieee::to_bits(m::median(points, points + 2)) == U(1));
  require_true(m::ieee::to_bits(m::quantile(points, points + 2, F(.5))) == U(1));
  require_true(m::ieee::to_bits(m::exclusive_quantile(points, points + 2, F(.5))) == U(1));
  constexpr F limit = micron::numeric_limits<F>::max();
  static_assert(m::ieee::to_bits(limit) == m::ieee::traits<F>::exp_mask - 1);
  static_assert(m::ieee::to_bits(micron::numeric_limits<F>::denorm_min()) == U(1));
  F same[]{ limit, limit }, opposite[]{ -limit, limit };
  require_true(m::median(same, same + 2) == limit && m::median(opposite, opposite + 2) == 0);
  constexpr F large = F(0x1p60);
  const F x[]{ 1, 0, -1 }, y[]{ large, 1, -large };
  const F extreme[]{ limit / 4, 1, -limit / 4 };
  const auto wide = st::moments(x, x + 3, extreme, extreme + 3);
  require_true(m::fabs(wide.regression_error({ x, 3 }, { extreme, 3 }) - F(.816496580927726)) < F(.000001));
  for ( u32 i = 0; i < 3; ++i )
    for ( u32 j = 0; j < 3; ++j ) {
      if ( i == j ) continue;
      const F a[]{ x[i], x[j], x[3 - i - j] }, b[]{ y[i], y[j], y[3 - i - j] };
      const auto fit = st::moments(a, a + 3, b, b + 3);
      require_true(fit.slope() == large && m::ieee::to_bits(fit.intercept()) == m::ieee::to_bits(F(1) / F(3)));
      require_true(m::fabs(fit.regression_error({ a, 3 }, { b, 3 }) - F(.816496580927726)) < F(.000001));
      require_true(m::fabs(st::z_test(b, b + 3, 0, 1) - F(.2818514308253865)) < F(.000001));
    }
}

template<class F>
void
frequencies()
{
  u32 state = 0xf139e572;
  F x[93]{}, upper[33]{};
  st::frequency_edge<F> scratch[34]{};
  u64 counts[36]{};
  for ( usize bins = 0; bins <= 33; ++bins ) {
    for ( usize i = 0; i < bins; ++i ) {
      state = state * 1664525u + 1013904223u;
      upper[i] = F(i32(state >> 28) - 8);
    }
    for ( usize i = 0; i < 93; ++i ) x[i] = F(i32(i) - 46) * F(.25);
    for ( usize n = 0; n <= 93; n += 3 ) {
      u64 expected[34]{};
      for ( usize i = 0; i < n; ++i ) {
        usize at = bins;
        for ( usize j = 0; j < bins; ++j )
          if ( x[i] <= upper[j] && (at == bins || upper[j] < upper[at]) ) at = j;
        ++expected[at];
      }
      counts[0] = counts[bins + 2] = 123;
      scratch[bins].index = 234;
      require_true(st::frequency<F>({ x, n }, { upper, bins }, { counts + 1, bins + 1 }, { scratch, bins }));
      require_true(counts[0] == 123 && counts[bins + 2] == 123 && scratch[bins].index == 234);
      for ( usize j = 0; j <= bins; ++j ) require_true(counts[j + 1] == expected[j]);
    }
  }
  F edges[]{ -F(0), F(0), 1 };
  F data[]{ -1, 0, 1, 2 };
  require_true(st::frequency<F>({ data, 4 }, { edges, 3 }, { counts, 4 }, { scratch, 3 }));
  require_true(counts[0] == 2 && !counts[1] && counts[2] == 1 && counts[3] == 1);
  require_true(!st::frequency<F>({ data, 4 }, { edges, 3 }, { counts, 4 }, { scratch, 2 }));
  require_true(!st::frequency<F>({ data, 4 }, { edges, 3 }, { counts, 3 }, { scratch, 3 }));
  data[0] = m::ieee::qnan_v<F>();
  require_true(!st::frequency<F>({ data, 4 }, { edges, 3 }, { counts, 4 }, { scratch, 3 }));
  edges[2] = m::ieee::inf_v<F>(0);
  require_true(!st::frequency<F>({}, { edges, 3 }, { counts, 4 }, { scratch, 3 }));
  require_true(counts[0] == 2 && !counts[1] && counts[2] == 1 && counts[3] == 1);
}

template<class F>
void
trimmed_samples()
{
  micron::array<F, 5> a{ 6, 1, 15, 2, 2 };
  require_true(st::trimmed_mean(a, .4) == F(10) / 3 && st::trimmed_mean(a, 1) == 2);
  micron::vector<F> b{ 2, 7 };
  require_true(st::trimmed_mean(b, .99) == F(4.5) && m::ieee::is_nan(st::trimmed_mean(b, 1)));
  require_true(m::ieee::is_nan(st::trimmed_mean<F>(nullptr, nullptr, 0)));
  const F limit = micron::numeric_limits<F>::max();
  F extreme[]{ limit, limit, limit, limit };
  require_true(st::trimmed_mean(extreme, extreme + 4, 0) == limit);
  extreme[2] = extreme[3] = -limit;
  require_true(st::trimmed_mean(extreme, extreme + 4, 0) == 0);
  F bad[]{ 3, 5, m::ieee::inf_v<F>(0), 1 };
  require_true(m::ieee::is_nan(st::trimmed_mean(bad, bad + 4, .5)) && bad[0] == 3 && bad[1] == 5 && bad[3] == 1);
  require_true(m::ieee::is_nan(st::trimmed_mean(a, -.01)) && m::ieee::is_nan(st::trimmed_mean(a, 1.01)));
  require_true(m::ieee::is_nan(st::trimmed_mean(a, m::ieee::qnan_v<f64>())));
  u32 seed = 0x87331b49;
  F input[65]{}, ordered[65]{}, work[67]{};
  for ( usize n = 1; n <= 65; ++n ) {
    seed = seed * 1664525u + 1013904223u;
    const F x = input[n - 1] = F(i32(seed >> 28) - 8);
    usize at = n - 1;
    while ( at && ordered[at - 1] > x ) {
      ordered[at] = ordered[at - 1];
      --at;
    }
    ordered[at] = x;
    for ( usize part = 0; part <= 32; ++part ) {
      const usize tail = n * part / 64;
      F sum = 0;
      for ( usize i = tail; i < n - tail; ++i ) sum += ordered[i];
      for ( usize i = 0; i < n; ++i ) work[i + 1] = input[i];
      work[0] = work[n + 1] = 100;
      const F observed = st::trimmed_mean(work + 1, work + n + 1, f64(part) / 32);
      require_true(work[0] == 100 && work[n + 1] == 100);
      require_true(n == tail * 2 ? m::ieee::is_nan(observed) : observed == sum / F(n - tail * 2));
    }
  }
}
}      // namespace

int
main()
{
  sb::test_case("scalar, slice, array and vector overloads, including in-place transforms");
  containers<f32>();
  containers<f64>();
  micron::array<char, 32> output{};
  require_true(m::binary64_to_decimal(output, 1.25).size == 4 && output[3] == '5');
  require_true(m::binary64_to_decimal(output, 1.25, 2).size == 3 && output[2] == '2');
  require_true(m::binary64_to_fixed(output, 2.5, { .places = 2 }).size == 4 && output[3] == '0');
  require_true(m::integer_to_fixed(output, -123, { .decimal_shift = -1 }).size == 3 && output[0] == '-');
  constexpr char peak[] = "18,446,744,073,709,551,615";
  require_true(m::integer_to_fixed(output, ~u64(0), { .grouped = true }).size == sizeof(peak) - 1);
  for ( usize i = 0; i + 1 < sizeof(peak); ++i ) require_true(output[i] == peak[i]);
  sb::end_test_case();
  sb::test_case("extreme midpoints and all permutations of a cancellation-sensitive fit");
  regressions<f32>();
  regressions<f64>();
  long double data[]{ 4, 6 };
  require_true(m::median(data, data + 2) == 5);
  sb::end_test_case();
  sb::test_case("centered moments preserve shape across dominant offsets, extreme scales, signs and permutations");
  central_statistics<f32>();
  central_statistics<f64>();
  sb::end_test_case();
  sb::test_case("symmetric trimming agrees with independently sorted samples and preserves guard cells");
  trimmed_samples<f32>();
  trimmed_samples<f64>();
  sb::end_test_case();
  sb::test_case("inclusive frequency intervals match a linear scan for unsorted, repeated, empty and signed edges");
  frequencies<f32>();
  frequencies<f64>();
  sb::end_test_case();
  return 1;
}
