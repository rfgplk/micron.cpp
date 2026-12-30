// Fixed-seed distribution property and histogram fuzzing.

#include "../../src/math/rng.hpp"
#include "../../src/std.hpp"

#include "../snowball/snowball.hpp"

using sb::end_test_case;
using sb::print;
using sb::require_true;
using sb::test_case;

using namespace micron;
using namespace micron::math;
using namespace micron::math::rng;

namespace
{

struct moments {
  f64 mean;
  f64 variance;
};

template<typename Sampler>
[[nodiscard]] moments
sample_moments(usize n, Sampler &&sample) noexcept
{
  f64 sum = 0.0;
  f64 squares = 0.0;
  for ( usize i = 0; i < n; ++i ) {
    const f64 x = f64(sample());
    sum += x;
    squares += x * x;
  }
  const f64 mean = sum / f64(n);
  return { mean, squares / f64(n) - mean * mean };
}

[[nodiscard]] bool
near(f64 a, f64 b, f64 tolerance) noexcept
{
  const f64 delta = a - b;
  return (delta < 0.0 ? -delta : delta) <= tolerance;
}

struct constant64 {
  using result_type = u64;
  u64 value;

  [[nodiscard]] u64
  next() noexcept
  {
    return value;
  }

  [[nodiscard]] u64
  next64() noexcept
  {
    return value;
  }
};

struct scripted_draws {
  u64 words[5];
  usize used = 0;

  u64
  next() noexcept
  {
    require_true(used < 5);
    return words[used++];
  }
};

template<typename T, typename Engine>
bool
check_integer_fill(Engine g, T lo, T hi) noexcept
{
  auto scalar = g;
  T out[260];
  for ( usize n = 0; n <= 257; ++n ) {
    out[0] = T(19);
    out[n + 1] = T(23);
    fill::fill_uniform_int(out + 1, n, g, lo, hi);
    if ( out[0] != T(19) || out[n + 1] != T(23) ) return false;
    for ( usize i = 0; i < n; ++i )
      if ( out[i + 1] != dist::uniform_int(scalar, lo, hi) ) return false;
    if ( g.next() != scalar.next() ) return false;
  }
  return true;
}

template<class F, typename Engine>
bool
check_normal_fill(Engine g) noexcept
{
  auto scalar = g;
  F out[260];
  for ( usize n = 0; n <= 257; ++n ) {
    out[0] = F(19);
    out[n + 1] = F(23);
    fill::fill_normal(out + 1, n, g, F(2), F(0.5));
    if ( out[0] != F(19) || out[n + 1] != F(23) ) return false;
    for ( usize i = 0; i < n; ++i )
      if ( out[i + 1] != dist::normal<F>(scalar, F(2), F(0.5)) ) return false;
    if ( g.next() != scalar.next() ) return false;
  }
  return true;
}

[[nodiscard]] bool
poisson_histogram() noexcept
{
  constexpr usize samples = 240000;
  constexpr usize bins = 18;
  u64 counts[bins]{};
  auto g = xoshiro256ss::from_seed(0xC6BC279692B5CC83ULL);
  dists::poisson_dist<i64> distribution(3.0);
  f64 sum = 0.0;
  f64 squares = 0.0;
  for ( usize i = 0; i < samples; ++i ) {
    const i64 x = distribution(g);
    if ( x < 0 ) return false;
    counts[usize(x) < bins ? usize(x) : bins - 1]++;
    sum += f64(x);
    squares += f64(x * x);
  }
  const f64 mean = sum / samples;
  const f64 variance = squares / samples - mean * mean;
  if ( !near(mean, 3.0, 0.03) || !near(variance, 3.0, 0.07) ) return false;

  f64 probability = math::fexp(-3.0);
  f64 chi_square = 0.0;
  f64 assigned = 0.0;
  for ( usize k = 0; k + 1 < bins; ++k ) {
    const f64 expected = probability * samples;
    if ( expected >= 20.0 ) {
      const f64 delta = f64(counts[k]) - expected;
      chi_square += delta * delta / expected;
    }
    assigned += probability;
    probability *= 3.0 / f64(k + 1);
  }
  const f64 tail_expected = (1.0 - assigned) * samples;
  if ( tail_expected >= 20.0 ) {
    const f64 delta = f64(counts[bins - 1]) - tail_expected;
    chi_square += delta * delta / tail_expected;
  }
  return chi_square < 32.0;
}

template<usize Bins>
[[nodiscard]] bool
binomial_histogram(i64 n, f64 p, u32 samples, f64 chi_limit, u64 seed) noexcept
{
  if ( n < 0 || usize(n + 1) > Bins ) return false;
  u64 counts[Bins]{};
  auto g = xoshiro256ss::from_seed(seed);
  dists::binomial_dist<i64, f64> distribution(n, p);
  f64 sum = 0.0;
  f64 squares = 0.0;
  for ( usize i = 0; i < samples; ++i ) {
    const i64 x = distribution(g);
    if ( x < 0 || x > n ) return false;
    counts[usize(x)]++;
    sum += f64(x);
    squares += f64(x * x);
  }

  const f64 target_mean = f64(n) * p;
  const f64 target_variance = target_mean * (1.0 - p);
  const f64 mean = sum / samples;
  const f64 variance = squares / samples - mean * mean;
  if ( !near(mean, target_mean, 0.06) || !near(variance, target_variance, 0.25) ) return false;

  const f64 q = 1.0 - p;
  f64 probability = math::mk::pow_ns::pow<f64>(q, f64(n));
  f64 chi_square = 0.0;
  for ( i64 k = 0; k <= n; ++k ) {
    const f64 expected = probability * samples;
    if ( expected >= 20.0 ) {
      const f64 delta = f64(counts[k]) - expected;
      chi_square += delta * delta / expected;
    }
    if ( k != n ) probability *= (f64(n - k) / f64(k + 1)) * (p / q);
  }
  return chi_square < chi_limit;
}

};      // namespace

int
main()
{
  print("=== RNG DISTRIBUTION FUZZ ===");

  test_case("closed and open uniform endpoints");
  {
    constant64 zero{ 0 };
    constant64 ones{ ~u64(0) };
    require_true(dist::uniform_real<f64>(zero) == 0.0);
    require_true(dist::uniform_real<f64>(ones) == 0x1.fffffffffffffp-1);
    const f64 low = dist::uniform_open_real<f64>(zero);
    const f64 high = dist::uniform_open_real<f64>(ones);
    require_true(low == 0x1.0p-53 && high == 0x1.fffffffffffffp-1);
    require_true(dist::uniform_open_real<f32>(zero) == 0x1.0p-24f);
    require_true(dist::uniform_open_real<f32>(ones) == 0x1.fffffep-1f);
    constant64 midpoint{ 0x8000000080000000ULL };
    require_true(dist::uniform_real<f64>(midpoint) == 0.5 + 0x1.0p-33);
    require_true(dist::uniform_open_real<f64>(midpoint) == 0.5 + 0x1.0p-33 + 0x1.0p-53);
    require_true(dist::uniform_open_real<f32>(midpoint) == 0.5f + 0x1.0p-24f);
    require_true(dist::exp_dist<f64>(zero) > 0.0);
  }
  end_test_case();

  test_case("ziggurat tail rejection and strip retry consume the expected words");
  {
    scripted_draws tail{ { 0xfffffffffffff800ULL, 0, ~u64(0), 0x8000000000000000ULL, 0 } };
    require_true(near(dist::normal_ziggurat<f64>(tail), 3.8438404004446767, 1e-14));
    require_true(tail.used == 5);
    scripted_draws strip{ { 0x8000000000000002ULL, ~u64(0), 0 } };
    require_true(dist::normal_ziggurat<f64>(strip) == 0.0);
    require_true(strip.used == 3);
  }
  end_test_case();

  test_case("invalid parameters terminate deterministically");
  {
    auto g = xoshiro256ss::from_seed(0x243F6A8885A308D3ULL);
    const f64 nan = math::ieee::qnan_v<f64>();
    dists::gamma_dist<f64> bad_gamma(nan, 1.0);
    dists::beta_dist<f64> bad_beta(1.0, nan);
    dists::binomial_dist<i64, f64> bad_binomial(100, nan);
    require_true(math::ieee::is_nan(bad_gamma(g)));
    require_true(math::ieee::is_nan(bad_beta(g)));
    require_true(bad_binomial(g) == 0);
    require_true(dist::poisson<i64>(g, nan) == 0);
    require_true(dist::poisson<i64>(g, 0x1p63) == 0);
    require_true(dist::poisson<i64>(g, math::ieee::inf_v<f64>(0)) == 0);
  }
  end_test_case();

  test_case("uniform integer exhaustive bounds");
  {
    auto g = xoshiro128ss::from_seed(0xDB4F0B9175AE2165ULL);
    bool ok = true;
    for ( u32 range = 1; range <= 257; ++range ) {
      u32 seen = 0;
      for ( usize i = 0; i < 4096; ++i ) {
        const u32 x = dist::uniform_uint_below<u32>(g, range);
        ok &= x < range;
        seen |= u32(1) << (x & 31u);
      }
      if ( range <= 32 ) ok &= seen == (range == 32 ? ~u32(0) : (u32(1) << range) - 1u);
    }
    for ( usize i = 0; i < 10000; ++i ) {
      const i64 x = dist::uniform_int<i64>(g, numeric_limits<i64>::min(), numeric_limits<i64>::max());
      (void)x;
    }
    require_true(ok);
  }
  end_test_case();

  test_case("bulk draws preserve scalar order and the next engine word");
  {
    auto g32 = xoshiro128ss::from_seed(0xb22db6489ee13c8aULL);
    auto g64 = xoshiro256ss::from_seed(0xd8bc55abba9a5c2dULL);
    require_true(check_integer_fill<u8>(g64, 19, 215));
    require_true(check_integer_fill<i16>(g32, -32768, 32767));
    require_true(check_integer_fill<i32>(g64, -9, -10));
    require_true(check_integer_fill<i32>(g64, 42, 42));
    require_true(check_integer_fill<u32>(g32, 0, 0x7fffffffu));
    require_true(check_integer_fill<u32>(g64, 0, 0x80000000u));
    require_true(check_integer_fill<i64>(g32, numeric_limits<i64>::min(), numeric_limits<i64>::max()));
    require_true(check_integer_fill<i64>(g64, -7, numeric_limits<i64>::max()));
    require_true(check_integer_fill<u64>(g32, 0, ~u64(1)));
    require_true(check_normal_fill<f32>(g32));
    require_true(check_normal_fill<f64>(g64));
  }
  end_test_case();

  test_case("normal f32/f64 tails and moments");
  {
    auto g64 = xoshiro256ss::from_seed(0x9E3779B97F4A7C15ULL);
    f64 min64 = 0.0, max64 = 0.0;
    const moments m64 = sample_moments(300000, [&] {
      const f64 x = dist::normal<f64>(g64);
      if ( x < min64 ) min64 = x;
      if ( x > max64 ) max64 = x;
      return x;
    });
    require_true(near(m64.mean, 0.0, 0.012));
    require_true(near(m64.variance, 1.0, 0.025));
    require_true(min64 < -3.5 && max64 > 3.5);

    auto g32 = xoshiro128ss::from_seed(0xA24BAED4963EE407ULL);
    const moments m32 = sample_moments(200000, [&] { return dist::normal<f32>(g32); });
    require_true(near(m32.mean, 0.0, 0.015));
    require_true(near(m32.variance, 1.0, 0.03));
  }
  end_test_case();

  test_case("upper quantiles from high precision probability sums use a single draw");
  {
    scripted_draws top{ { ~u64(0), ~u64(0), ~u64(0), ~u64(0), ~u64(0) } };
    require_true(dists::binomial_dist<>(100000, 1e-5)(top) == 17);
    require_true(dists::binomial_dist<>(100000, 1.0 - 1e-5)(top) == 99983);
    require_true(dists::poisson_dist<>(4.0)(top) == 29);
    require_true(dists::poisson_dist<>(8.0)(top) == 41);
    require_true(dists::poisson_dist<>(9.9)(top) == 45);
    require_true(top.used == 5);
    scripted_draws high{ { 0xffff000000000000ULL, 0xffffffffffffffffULL, 0xffffffffffffffffULL } };
    require_true(dists::binomial_dist<>(100, 0.07)(high) == 20);
    require_true((dists::binomial_dist<i32, f32>(100000, 1e-5f)(high) == 10));
    require_true(dists::binomial_dist<i32>(numeric_limits<i32>::max(), 1e-9)(high) == 23);
    require_true(high.used == 3);
  }
  end_test_case();

  test_case("transformed rejection discards unrepresentable proposals before conversion");
  {
    scripted_draws large{ { ~u64(0), ~u64(0), 0x8000000000000000ULL, 0x8000000000000000ULL } };
    require_true(dist::poisson<i64>(large, 1.0e9) == 1000000000);
    require_true(large.used == 4);
    scripted_draws broad{ { ~u64(0), ~u64(0), 0x4000000000000000ULL } };
    require_true(dists::binomial_dist<i32>(100, 0.3)(broad) == 30);
    require_true(broad.used == 3);
  }
  end_test_case();

  test_case("exact Poisson samplers");
  {
    require_true(poisson_histogram());

    auto g40 = xoshiro256ss::from_seed(0x8CB92BA72F3D8DD7ULL);
    dists::poisson_dist<i64> p40(40.0);
    const moments m40 = sample_moments(180000, [&] { return p40(g40); });
    require_true(near(m40.mean, 40.0, 0.12));
    require_true(near(m40.variance, 40.0, 0.7));

    auto g1000 = xoshiro256ss::from_seed(0x4F1BBCDCBFA54001ULL);
    dists::poisson_dist<i64> p1000(1000.0);
    const moments m1000 = sample_moments(160000, [&] { return p1000(g1000); });
    require_true(near(m1000.mean, 1000.0, 0.35));
    require_true(near(m1000.variance, 1000.0, 7.0));

    auto a = xoshiro256ss::from_seed(0x94D049BB133111EBULL);
    auto b = a;
    dists::poisson_dist<i64> cached(73.0);
    bool same = true;
    for ( usize i = 0; i < 10000; ++i ) same &= dist::poisson<i64>(a, 73.0) == cached(b);
    require_true(same);

    constant64 ones{ ~u64(0) };
    dists::poisson_dist<i64> tail(9.9);
    const i64 extreme = tail(ones);
    require_true(extreme > 31 && extreme < 100);
  }
  end_test_case();

  test_case("exact binomial direct kernel histogram");
  {
    require_true(binomial_histogram<17>(16, 0.35, 240000, 38.0, 0xD1342543DE82EF95ULL));
  }
  end_test_case();

  test_case("small-binomial branchless CDF differential fuzz");
  {
    constexpr f64 probabilities[] = { 0.01, 0.2, 0.35, 0.8, 0.99 };
    bool ok = true;
    for ( i64 n = 1; n <= 16; ++n ) {
      for ( f64 p : probabilities ) {
        auto g = xoshiro256ss::from_seed(0xA4093822299F31D0ULL ^ u64(n) ^ u64(p * 1000.0));
        auto oracle = g;
        dists::binomial_dist<i64, f64> distribution(n, p);
        const bool flip = p > 0.5;
        const f64 r = flip ? 1.0 - p : p;
        const f64 odds = r / (1.0 - r);
        for ( usize sample = 0; sample < 4096; ++sample ) {
          const f64 u = dist::uniform_real<f64>(oracle);
          f64 mass = math::mk::pow_ns::pow<f64>(1.0 - r, f64(n));
          f64 cumulative = mass;
          i64 expected = 0;
          while ( u > cumulative && expected < n ) {
            mass *= f64(n - expected) * odds / f64(expected + 1);
            cumulative += mass;
            ++expected;
          }
          if ( distribution(g) != (flip ? n - expected : expected) ) ok = false;
        }
      }
    }
    require_true(ok);
  }
  end_test_case();

  test_case("binomial inversion matches scalar cumulative probabilities across the table boundary");
  {
    auto g = xoshiro256ss::from_seed(0x9bbdd4815791aa23ULL);
    auto oracle = g;
    constexpr i64 trials[] = { 17, 100, 10000 };
    for ( i64 n : trials ) {
      const f64 p = n == 17 ? 0.49 : 9.95 / f64(n);
      dists::binomial_dist<> distribution(n, p);
      const f64 start = math::mk::pow_ns::pow<f64>(1 - p, f64(n));
      for ( usize i = 0; i < 8192; ++i ) {
        const f64 u = dist::uniform_real<f64>(oracle);
        f64 mass = start, cumulative = mass;
        i64 k = 0;
        while ( u > cumulative && k < n ) {
          mass *= (n - k) * p / ((k + 1) * (1 - p));
          cumulative += mass;
          ++k;
        }
        require_true(distribution(g) == k);
      }
    }
    require_true(g.next() == oracle.next());
  }
  end_test_case();

  test_case("exact binomial half kernel histogram");
  {
    require_true(binomial_histogram<101>(100, 0.5, 220000, 60.0, 0xF1357AEA2E62A9C5ULL));
  }
  end_test_case();

  test_case("exact binomial BTRD moments and boundaries");
  {
    auto g = xoshiro256ss::from_seed(0xC13FA9A902A6328FULL);
    dists::binomial_dist<i64, f64> broad(10000, 0.01);
    const moments m = sample_moments(180000, [&] { return broad(g); });
    require_true(near(m.mean, 100.0, 0.10));
    require_true(near(m.variance, 99.0, 0.8));

    dists::binomial_dist<i64, f64> p0(29, 0.0);
    dists::binomial_dist<i64, f64> p1(29, 1.0);
    require_true(p0(g) == 0 && p1(g) == 29);
    require_true(p0.pmf(0) == 1.0 && p1.pmf(29) == 1.0);
    constant64 ones{ ~u64(0) };
    dists::binomial_dist<i64, f64> inversion_edge(17, 0.49);
    const i64 edge = inversion_edge(ones);
    require_true(edge >= 0 && edge <= 17);
  }
  end_test_case();

  test_case("density limits and point masses at the support boundary");
  {
    require_true(ieee::is_inf(dists::chi2_dist<>(1.0).pdf(0.0)));
    require_true(dists::chi2_dist<>(2.0).pdf(0.0) == 0.5);
    require_true(dists::chi2_dist<>(4.0).pdf(0.0) == 0.0);
    require_true(ieee::is_inf(dists::f_dist<>(1.0, 4.0).pdf(0.0)));
    require_true(dists::f_dist<>(2.0, 4.0).pdf(0.0) == 1.0);
    require_true(dists::f_dist<>(3.0, 4.0).pdf(0.0) == 0.0);
    const dists::negative_binomial_dist<> certain(2.0, 1.0);
    require_true(certain.pmf(0) == 1.0 && certain.pmf(1) == 0.0);
  }
  end_test_case();

  test_case("large gamma shapes converge near the mean");
  {
    require_true(near(dists::gamma_dist<>(100000.0).cdf(100000.0), 0.5004205221103652, 1e-10));
    require_true(near(dists::gamma_dist<>(100000.5).cdf(100000.5), 0.5004205210590637, 1e-8));
  }
  end_test_case();

  test_case("beta retains the ratio when both gamma samples underflow");
  {
    constant64 zero{ 0 };
    dists::beta_dist<> tiny(0.0001, 0.0001);
    require_true(near(tiny(zero), 0.5, 1e-12));
    auto g = splitmix64::from_seed(0x10ULL);
    const auto m = sample_moments(8192, [&] { return tiny(g); });
    require_true(near(m.mean, 0.5, 0.025) && near(m.variance, 0.25, 0.005));
  }
  end_test_case();

  test_case("weighted choice skips empty intervals and uses half open boundaries");
  {
    constexpr i32 items[] = { 10, 11, 12, 13 };
    constexpr f64 weights[] = { 0, 1, 1, 0 };
    scripted_draws g{ { 0, 0x8000000000000000ULL, ~u64(0) } };
    require_true(dists::choice(items, weights, 4, g) == 11);
    require_true(dists::choice(items, weights, 4, g) == 12);
    require_true(dists::choice(items, weights, 4, g) == 12);
  }
  end_test_case();

  test_case("geometric draws truncate nonnegative counts and saturate at the result limit");
  {
    constant64 zero{ 0 };
    constant64 quarter{ 0x4000000000000000ULL };
    require_true(dists::geometric_dist<i32>(0.25)(quarter) == 4);
    require_true(dists::geometric_dist<i32>(1e-12)(zero) == numeric_limits<i32>::max());
    require_true(dists::geometric_dist<i8>(0.5)(zero) == numeric_limits<i8>::max());
  }
  end_test_case();

  test_case("geometric and transformed continuous samplers");
  {
    auto g = xoshiro256ss::from_seed(0x91E10DA5C79E7B1DULL);
    dists::geometric_dist<i64, f64> geometric(0.5);
    const moments gm = sample_moments(220000, [&] { return geometric(g); });
    require_true(near(gm.mean, 1.0, 0.025));
    require_true(near(gm.variance, 2.0, 0.08));

    dists::gamma_dist<f64> gamma_small(0.5, 1.25);
    const moments ga = sample_moments(160000, [&] { return gamma_small(g); });
    require_true(near(ga.mean, 0.625, 0.012));
    require_true(near(ga.variance, 0.78125, 0.04));

    dists::beta_dist<f64> beta(2.0, 5.0);
    const moments be = sample_moments(160000, [&] { return beta(g); });
    require_true(near(be.mean, 2.0 / 7.0, 0.006));
    require_true(near(be.variance, 10.0 / (49.0 * 8.0), 0.002));
  }
  end_test_case();

  print("=== RNG DISTRIBUTION FUZZ PASSED ===");
  return 1;
}
