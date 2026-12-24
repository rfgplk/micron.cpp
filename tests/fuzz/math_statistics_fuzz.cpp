//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../../src/math.hpp"
#include "../snowball/snowball.hpp"

namespace
{
namespace m = micron::math;
namespace st = m::statistics;
using sb::require_true;

struct generator {
  u32 state;

  u32
  next()
  {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
  }
};

__micron_math_precise_begin bool
near(f64 a, f64 b, f64 tolerance)
{
  return m::ieee::is_finite(a) && m::fabs(a - b) <= tolerance * (1 + m::fabs(b));
}

template<class F>
void
paired()
{
  generator rng{ 0xd3c9410bu };
  const f64 tolerance = sizeof(F) == 4 ? 0.00005 : 2e-12;
  for ( u32 trial = 0; trial < 2048; ++trial ) {
    const usize n = 3 + rng.next() % 62;
    F x[64], y[64];
    i64 sx = 0, sy = 0, xx = 0, yy = 0, xy = 0;
    for ( usize i = 0; i < n; ++i ) {
      const i64 a = i64(rng.next() % 61) - 30, b = i64(rng.next() % 123) - 61;
      x[i] = F(a);
      y[i] = F(b);
      sx += a;
      sy += b;
      xx += a * a;
      yy += b * b;
      xy += a * b;
    }
    const auto fit = st::moments(x, x + n, y, y + n);
    const i64 a = i64(n) * xx - sx * sx, b = i64(n) * yy - sy * sy, c = i64(n) * xy - sx * sy;
    require_true(fit.count == n && near(fit.covariance(), f64(c) / f64(n * n), tolerance));
    require_true(near(fit.covariance(true), f64(c) / f64(n * (n - 1)), tolerance));
    if ( !a || !b ) {
      require_true(m::ieee::is_nan(fit.correlation()));
      continue;
    }
    const f64 slope = f64(c) / a;
    const f64 intercept = f64(sy * a - sx * c) / f64(i64(n) * a);
    require_true(near(fit.slope(), slope, tolerance) && near(fit.intercept(), intercept, tolerance));
    require_true(near(fit.r_squared(), f64(c * c) / f64(a * b), tolerance));
    const F query = F(i32(rng.next() % 63) - 31);
    require_true(near(fit.forecast(query), slope * query + intercept, tolerance));
    f64 residual = 0;
    for ( usize i = 0; i < n; ++i ) {
      const f64 error = f64(y[i]) - slope * x[i] - intercept;
      residual += error * error;
    }
    const f64 observed = fit.regression_error({ x, n }, { y, n });
    require_true(near(observed * observed, residual / f64(n - 2), tolerance));
  }
}

template<class F>
void
positive_means()
{
  generator rng{ 0xb9a703e1u };
  for ( u32 trial = 0; trial < 2048; ++trial ) {
    const usize n = 2 * (1 + rng.next() % 32);
    F values[64];
    const u32 center = 8 + rng.next() % 16;
    u64 scaled_sum = 0;
    for ( usize i = 0; i < n; i += 2 ) {
      const u32 shift = rng.next() % 9;
      values[i] = F(1u << (center - shift));
      values[i + 1] = F(1u << (center + shift));
      scaled_sum += (1u << (8 + shift)) + (1u << (8 - shift));
    }
    // Every pair has product 2^(2*center). The reciprocals share denominator 2^(center+8).
    const f64 harmonic = f64(n) * f64(u64(1) << (center + 8)) / scaled_sum;
    require_true(st::geometric_mean(values, values + n) == F(1u << center));
    require_true(near(st::harmonic_mean(values, values + n), harmonic, sizeof(F) == 4 ? 2e-7 : 4e-16));
  }
}

void
bounded_products()
{
  generator rng{ 0xd97f3b12u };
  for ( u32 i = 0; i < 16384; ++i ) {
    const u32 x = rng.next(), y = rng.next();
    u32 a = x, b = y;
    while ( b ) {
      const u32 r = a % b;
      a = b;
      b = r;
    }
    const u64 expected = a ? u64(x) * y / a : 0;
    const u32 bound = rng.next();
    const auto small = m::bounded_lcm(x, y, bound);
    require_true(small.overflow == (expected > bound) && small.value == (expected > bound ? 0 : expected));
    const auto wide = m::bounded_lcm<u64>(x, y, expected);
    require_true(!wide.overflow && wide.value == expected);
    if ( expected ) require_true(m::bounded_lcm<u64>(x, y, expected - 1).overflow);
  }
}

template<class F>
void
order_statistics()
{
  generator rng{ 0x7d9a4f05u };
  for ( usize trial = 0; trial < 4096; ++trial ) {
    const usize n = 1 + rng.next() % 97;
    F v[97], ordered[97];
    usize counts[17]{};
    for ( usize i = 0; i < n; ++i ) {
      const u32 value = rng.next() % 17;
      v[i] = F(i32(value) - 8);
      ++counts[value];
    }
    usize pos = 0, best = 0;
    for ( usize k = 0; k < 17; ++k ) {
      if ( counts[k] > counts[best] ) best = k;
      const auto rank = st::rank(v, v + n, F(i32(k) - 8), true);
      require_true(rank.preceding == pos && rank.matches == counts[k]);
      for ( usize j = 0; j < counts[k]; ++j ) ordered[pos++] = F(i32(k) - 8);
    }
    const u32 q = rng.next() % 257;
    const usize index = q * (n - 1), lo = index / 256, hi = lo + (index % 256 != 0);
    const F expected = (ordered[lo] * F(256 - index % 256) + ordered[hi] * F(index % 256)) / F(256);
    require_true(m::quantile(v, v + n, F(q) / F(256)) == expected);
    require_true(m::median(v, v + n) == (ordered[n / 2] + ordered[(n - 1) / 2]) / F(2));
    const auto mode = st::mode(v, v + n);
    require_true(counts[best] == 1 ? m::ieee::is_nan(mode) : mode == F(i32(best) - 8));
    for ( usize i = 0; i < n; ++i ) require_true(v[i] == ordered[i]);
  }
}

void
binomial_jumps()
{
  for ( u32 bits = 1; bits <= 6; ++bits ) {
    const u32 base = 1u << bits;
    for ( u32 a = 1; a < base; a += 2 ) {
      const f64 p = f64(a) / base;
      u64 ways[54]{ 1 };
      for ( u32 n = 1; n * bits <= 53; ++n ) {
        for ( u32 k = n; k; --k ) ways[k] = ways[k] * (base - a) + ways[k - 1] * a;
        ways[0] *= base - a;
        const f64 denominator = f64(u64(1) << (n * bits));
        u64 prefix = 0;
        for ( u32 k = 0; k <= n; ++k ) {
          prefix += ways[k];
          const f64 q = f64(prefix) / denominator;
          require_true(st::binomial_mass(k, n, p) == f64(ways[k]) / denominator);
          require_true(st::binomial_cumulative(k, n, p) == q);
          require_true(st::binomial_quantile(q, n, p) == k);
          if ( k < n ) require_true(st::binomial_quantile(m::ieee::next_up(q), n, p) == k + 1);
        }
      }
    }
  }
}

void
discrete_inverses()
{
  generator rng{ 0x623cb01fu };
  for ( u32 i = 0; i < 2048; ++i ) {
    const f64 mean = f64(64 + rng.next() % 4033) / 16;
    const f64 alpha = f64(1 + rng.next() % 65534) / 65536;
    f64 term = m::mk::exp_ns::exp<f64>(-mean), sum = term;
    u32 count = 0;
    while ( sum < alpha && count < 512 ) {
      term *= mean / ++count;
      sum += term;
    }
    require_true(count < 512 && st::poisson_quantile(alpha, mean) == count);
    const u32 n = 64 + rng.next() % 10000;
    const f64 p = f64(1 + rng.next() % 4095) / 4096;
    const f64 quantile = st::binomial_quantile(alpha, n, p);
    require_true(quantile >= 0 && quantile <= n);
    const u32 k = u32(quantile);
    require_true(st::binomial_cumulative(k, n, p) >= alpha && (!k || st::binomial_cumulative(k - 1, n, p) < alpha));
  }
}

// Integrate the normal density term by term on [-3,3].
f64
normal_reference(f64 x)
{
  f64 term = x, sum = x;
  for ( u32 k = 1; k < 48; ++k ) {
    term *= (-x * x) / (2 * k);
    sum += term / (2 * k + 1);
  }
  return .5 + .39894228040143267794 * sum;
}

void
continuous()
{
  generator rng{ 0xaaf0463du };
  for ( usize i = 0; i < 4096; ++i ) {
    const f64 x = f64(i32(rng.next() % 24577) - 12288) / 4096;
    const f64 expected = normal_reference(x);
    require_true(near(st::normal_cumulative(x), expected, 3e-15));
    require_true(near(st::normal_quantile(expected), x, 3e-13));
    const f64 p = f64(1 + rng.next() % 65534) / 65536;
    const f64 scale = f64(1 + rng.next() % 128) / 16;
    const f64 shape = .5 + f64(rng.next() % 64) / 8;
    require_true(near(st::weibull_cumulative(st::weibull_quantile(p, shape, scale), shape, scale), p, 2e-14));
    require_true(near(st::exponential_cumulative(st::exponential_quantile(p, scale), scale), p, 3e-15));
    require_true(near(st::lognormal_cumulative(st::lognormal_quantile(p, x, scale), x, scale), p, 3e-14));
    const f64 z = st::normal_quantile(p);
    require_true(near(st::normal_cumulative(z), p, 3e-15));
    const f64 q = st::poisson_quantile(p, scale);
    require_true(q >= 0 && q < 128 && st::poisson_cumulative(u32(q), scale) >= p);
    if ( q ) require_true(st::poisson_cumulative(u32(q) - 1, scale) < p);
  }
}

void
fixed_display()
{
  generator rng{ 0x5c928f17u };
  for ( u32 i = 0; i < 8192; ++i ) {
    const u32 units = rng.next() >> 2;
    const bool negative = rng.next() & 1;
    const m::fixed_decimal_options options{ rng.next() % 5, i32(rng.next() % 5) - 2, bool(rng.next() & 1), bool(rng.next() & 1) };
    const f64 value = (negative ? -f64(units) : f64(units)) / 64;
    u64 numerator = units, denominator = 64;
    const i32 power = i32(options.places) + options.decimal_shift;
    for ( i32 k = 0; k < power; ++k ) numerator *= 10;
    for ( i32 k = power; k < 0; ++k ) denominator *= 10;
    u64 digits = numerator / denominator;
    const u64 twice = 2 * (numerator % denominator);
    if ( twice > denominator || (twice == denominator && (options.ties_away || (digits & 1))) ) ++digits;
    char reversed[32], text[32];
    usize n = 0;
    for ( u32 k = 0; k < options.places; ++k ) {
      reversed[n++] = char('0' + digits % 10);
      digits /= 10;
    }
    if ( options.places ) reversed[n++] = '.';
    u32 whole = 0;
    do {
      if ( options.grouped && whole && whole % 3 == 0 ) reversed[n++] = ',';
      reversed[n++] = char('0' + digits % 10);
      digits /= 10;
      ++whole;
    } while ( digits );
    if ( negative ) reversed[n++] = '-';
    for ( auto &c : text ) c = '#';
    require_true(m::binary64_to_fixed(text, n - 1, value, options).error == m::decimal_error::short_output);
    for ( char c : text ) require_true(c == '#');
    require_true(m::binary64_to_fixed(text, n, value, options).size == n && text[n] == '#');
    for ( usize k = 0; k < n; ++k ) require_true(text[k] == reversed[n - k - 1]);
  }
}

template<class F>
void
decimal_grid()
{
  generator rng{ 0xe9f1302bu };
  for ( u32 i = 0; i < 16384; ++i ) {
    const u32 units = rng.next() % 1000000;
    const bool negative = rng.next() & 1;
    const F x = F(units) / F(1000);
    const i32 places = i32(rng.next() % 7) - 3;
    u32 step = 1;
    for ( i32 k = places; k < 3; ++k ) step *= 10;
    for ( u32 mode = 0; mode < 3; ++mode ) {
      const u32 rem = units % step;
      const bool up = mode == 0 ? 2 * rem >= step : mode == 2 && rem;
      const F target = F((units / step + up) * step) / F(1000);
      const auto result = m::round_decimal(negative ? -x : x, places, m::decimal_direction(mode));
      const auto sign = negative ? m::ieee::traits<F>::sign_mask : 0;
      require_true(m::ieee::to_bits(result) == (m::ieee::to_bits(target) | sign));
      require_true(m::ieee::to_bits(m::round_decimal(result, places, m::decimal_direction(mode))) == m::ieee::to_bits(result));
    }
  }
}

__micron_math_precise_end
}      // namespace

int
main()
{
  sb::test_case("integer sums and independent least squares residuals");
  paired<f32>();
  paired<f64>();
  sb::end_test_case();
  sb::test_case("bounded least common multiples and independent power-of-two mean oracles");
  bounded_products();
  positive_means<f32>();
  positive_means<f64>();
  sb::end_test_case();
  sb::test_case("counting sort oracle for ranks, modes, medians and interpolated quantiles");
  order_statistics<f32>();
  order_statistics<f64>();
  sb::end_test_case();
  sb::test_case("exact integer binomial convolution at every representable dyadic jump through 53 bits");
  binomial_jumps();
  sb::end_test_case();
  sb::test_case("Poisson recurrence and binomial CDF brackets for wide discrete distributions");
  discrete_inverses();
  sb::end_test_case();
  sb::test_case("integrated normal density and randomized distribution inverses");
  continuous();
  sb::end_test_case();
  sb::test_case("decimal quotient and remainder oracle across seven precisions");
  fixed_display();
  decimal_grid<f32>();
  decimal_grid<f64>();
  sb::end_test_case();
  return 1;
}
