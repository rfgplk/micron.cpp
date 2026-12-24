// math_reduce.cpp
// Snowball tests for math::reduce — sum/mean/var/std/min/max/median/cumsum.

#include "../../src/math/blas/level1.hpp"
#include "../../src/math/reduce.hpp"
#include "../../src/math/statistics.hpp"
#include "../../src/std.hpp"
#include "../../src/vector/vector.hpp"

#include "../snowball/snowball.hpp"

using sb::end_test_case;
using sb::print;
using sb::require;
using sb::require_true;
using sb::test_case;

using namespace micron;
using namespace micron::math;

static bool
near(f64 a, f64 b, f64 eps = 1e-12)
{
  f64 d = a - b;
  return (d < 0 ? -d : d) < eps;
}

__micron_math_precise_begin int
main()
{
  print("=== REDUCE TESTS ===");
  test_case("in-place mode and compensated squared norm agree with scalar counts and integer sums");
  {
    u32 seed = 0xa57918e3;
    f64 sample[259]{};
    for ( usize length = 0; length <= 257; ++length ) {
      usize counts[61]{};
      i64 squares = 0;
      for ( usize i = 0; i < length; ++i ) {
        seed = 1664525u * seed + 1013904223u;
        const usize bin = seed % 61;
        ++counts[bin];
        const i64 n = i64(bin) - 30;
        sample[i + 1] = f64(n);
        squares += n * n;
      }
      sample[0] = 123;
      sample[length + 1] = 456;
      usize best = 0;
      for ( usize bin = 1; bin < 61; ++bin )
        if ( counts[bin] > counts[best] ) best = bin;
      require(blas::level1::dot_kahan<f64>(sample + 1, sample + length + 1, sample + 1) == f64(squares));
      const f64 result = statistics::mode<f64>({ sample + 1, length });
      require(counts[best] > 1 ? result == f64(best) - 30 : ieee::is_nan(result));
      require(sample[0] == 123 && sample[length + 1] == 456);
      for ( usize i = 1; i < length; ++i ) require(sample[i] <= sample[i + 1]);
    }
    f64 ties[]{ 12, 12, -0.0, 0.0 };
    require(statistics::mode<f64>({ ties, 4 }) == 0);
    f64 invalid[]{ 3, 3, ieee::qnan_v<f64>() };
    const f64 result = statistics::mode<f64>({ invalid, 3 });
    require(ieee::is_nan(result));
  }
  end_test_case();

  test_case("sum / prod");
  {
    f64 a[5] = { 1, 2, 3, 4, 5 };
    require_true(near(sum<f64>(a, a + 5), 15.0));
    require_true(near(prod<f64>(a, a + 5), 120.0));

    f64 empty[1];
    require_true(near(sum<f64>(empty, empty), 0.0));
  }
  end_test_case();

  test_case("kahan_sum / neumaier_sum stability");
  {
    // Classic ill-conditioned sum: 1 + (many tiny) + (-1).
    f64 v[100002];
    v[0] = 1e16;
    for ( int i = 1; i <= 100000; ++i ) v[i] = 1.0;
    v[100001] = -1e16;
    f64 ks = kahan_sum<f64>(v, v + 100002);
    f64 ns = neumaier_sum<f64>(v, v + 100002);
    require_true(near(ks, 100000.0, 1e-6));
    require_true(near(ns, 100000.0, 1e-6));
  }
  end_test_case();

  test_case("mean / var / std_dev (Welford)");
  {
    f64 v[5] = { 2, 4, 4, 4, 5 };
    require_true(near(mean<f64>(v, v + 5), 3.8));
    // Population variance: Σ(xᵢ−μ)² / n = 4.8 / 5 = 0.96
    require_true(near(var<f64>(v, v + 5), 0.96, 1e-12));
    require_true(near(std_dev<f64>(v, v + 5), 0.9797958971132712, 1e-9));
  }
  end_test_case();

  test_case("paired moments compute covariance and a linear fit from centered observations");
  {
    constexpr f64 x[]{ 0, 1, 2 }, y[]{ 1, 4, 3 };
    constexpr auto fit = statistics::moments<f64>({ x, 3 }, { y, 3 });
    static_assert(fit.count == 3 && fit.slope() == 1 && fit.covariance(true) == 1);
    require_true(near(fit.covariance(), 2.0 / 3.0));
    require_true(near(fit.intercept(), 5.0 / 3.0));
    require_true(near(fit.forecast(4.0), 17.0 / 3.0));
    require_true(near(fit.forecast(-0.25), 17.0 / 12.0));
    require(fit.forecast(0.0), fit.intercept());
    require_true(near(fit.r_squared(), 3.0 / 7.0));
    require_true(near(fit.regression_error({ x, 3 }, { y, 3 }), 1.632993161855452));
    constexpr f32 xf[]{ 4, 5, 6 }, yf[]{ 2, 4, 6 };
    constexpr auto fitf = statistics::moments<f32>({ xf, 3 }, { yf, 3 });
    static_assert(fitf.slope() == 2 && fitf.intercept() == -6);
    static_assert(fitf.forecast(10) == 14 && fitf.forecast(1) == -4);
  }
  end_test_case();

  test_case("paired moments retain small deviations and can scale disparate magnitudes");
  {
    constexpr f64 origin = 0x1p52;
    constexpr f64 x[]{ origin, origin + 1, origin + 2, origin + 3 };
    constexpr f64 y[]{ origin, origin - 2, origin - 4, origin - 6 };
    const auto fit = statistics::moments<f64>({ x, 4 }, { y, 4 });
    require(fit.slope(), -2.0);
    require(fit.intercept(), 3 * origin);
    require(fit.forecast(origin + 4), origin - 8);
    require_true(near(fit.correlation(), -1.0));
    require(fit.covariance(), -2.5);
    require(fit.regression_error({ x, 4 }, { y, 4 }), 0.0);
    const f64 large[]{ -0x1.fffffffffffffp1023, 0x1.fffffffffffffp1023 };
    const f64 tiny[]{ -0x1p-1022, 0x1p-1022 };
    const auto scaled = statistics::moments<f64>({ large, 2 }, { tiny, 2 });
    require(scaled.forecast(large[1]), tiny[1]);
    require(statistics::moments<f64>({ tiny, 2 }, { large, 2 }).forecast(tiny[0]), large[0]);
    require(statistics::moments<f64>({ large, 2 }, { large, 2 }).forecast(0x1p-1074), 0x1p-1074);
    require_true(near(scaled.correlation(), 1.0));
    require_true(near(scaled.covariance(), 0x1.fffffffffffffp1));
    require_true(ieee::is_inf(statistics::moments<f64>({ large, 2 }, { large, 2 }).covariance()));
    constexpr f64 subnormal[]{ 0, 0x1p-1074 };
    const auto small = statistics::moments<f64>({ subnormal, 2 }, { subnormal, 2 });
    require(small.slope(), 1.0);
    require(small.x_exponent, -1074);
    require(small.forecast(large[1]), large[1]);
    require(small.forecast(-1), -1.0);
    constexpr f64 constant[]{ 3, 3 };
    require(statistics::moments<f64>({ subnormal, 2 }, { constant, 2 }).forecast(large[1]), 3.0);
    require_true(ieee::is_nan(small.forecast(ieee::inf_v<f64>(0))));
  }
  end_test_case();

  test_case("unavailable paired estimates leave the computable covariance intact");
  {
    const f64 x[]{ 3, 3, 3 }, y[]{ 2, 5, 8 };
    const auto fit = statistics::moments<f64>({ x, 3 }, { y, 3 });
    require(fit.covariance(), 0.0);
    require_true(ieee::is_nan(fit.slope()) && ieee::is_nan(fit.correlation()) && ieee::is_nan(fit.intercept()));
    require_true(ieee::is_nan(fit.forecast(1.0)));
    require_true(ieee::is_nan(fit.regression_error({ x, 3 }, { y, 3 })));
    const auto one = statistics::moments<f64>({ x, 1 }, { y, 1 });
    require(one.covariance(), 0.0);
    require_true(ieee::is_nan(one.covariance(true)));
    const f64 invalid[]{ ieee::inf_v<f64>(0), 0.0, 1.0 };
    require(statistics::moments<f64>({ x, 3 }, { invalid, 3 }).count, usize(0));
    require(statistics::moments<f64>({ x, 3 }, { y, 2 }).count, usize(0));
    require(statistics::moments<f64>({}, {}).count, usize(0));
  }
  end_test_case();

  test_case("min / max / argmin / argmax / ptp");
  {
    f64 v[6] = { 3, 1, 4, 1, 5, 9 };
    require_true(near(micron::math::min<f64>(v, v + 6), 1.0));
    require_true(near(micron::math::max<f64>(v, v + 6), 9.0));
    require(usize(argmin<f64>(v, v + 6)), usize(1));
    require(usize(argmax<f64>(v, v + 6)), usize(5));
    require_true(near(ptp<f64>(v, v + 6), 8.0));
  }
  end_test_case();

  test_case("median / quantile");
  {
    f64 odd[5] = { 5, 1, 4, 2, 3 };
    require_true(near(median<f64>(odd, odd + 5), 3.0));

    f64 even[6] = { 5, 1, 4, 2, 3, 6 };
    require_true(near(median<f64>(even, even + 6), 3.5));

    f64 q[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    require_true(near(quantile<f64>(q, q + 10, 0.5), 4.5, 1e-10));
    require_true(near(quantile<f64>(q, q + 10, 0.0), 0.0, 1e-10));
    require_true(near(quantile<f64>(q, q + 10, 1.0), 9.0, 1e-10));
  }
  end_test_case();

  test_case("nth selection matches an independent insertion sort for ties and every short position");
  {
    u32 seed = 0x91730f53u;
    for ( usize size = 1; size <= 32; ++size ) {
      for ( usize pass = 0; pass < 16; ++pass ) {
        i32 data[32], ordered[32], selected[32];
        for ( usize i = 0; i < size; ++i ) {
          seed = seed * 1664525u + 1013904223u;
          data[i] = i32(seed % 19) - 9;
          ordered[i] = data[i];
        }
        for ( usize i = 1; i < size; ++i ) {
          const i32 current = ordered[i];
          usize slot = i;
          while ( slot && ordered[slot - 1] > current ) {
            ordered[slot] = ordered[slot - 1];
            --slot;
          }
          ordered[slot] = current;
        }
        for ( usize k = 0; k < size; ++k ) {
          for ( usize i = 0; i < size; ++i ) selected[i] = data[i];
          require(nth_element(selected, selected + size, k), ordered[k]);
          for ( usize i = 0; i < k; ++i ) require_true(selected[i] <= ordered[k]);
          for ( usize i = k + 1; i < size; ++i ) require_true(selected[i] >= ordered[k]);
        }
      }
    }
  }
  end_test_case();

  test_case("inclusive and exclusive quantiles cover their endpoints and finite extreme interpolation");
  {
    f64 values[]{ 10, 2, 0, 2 };
    require(quantile<f64>(values, values + 4, .25), 1.5);
    require(exclusive_quantile<f64>(values, values + 4, .2), 0.0);
    require(exclusive_quantile<f64>(values, values + 4, .8), 10.0);
    require(exclusive_quantile<f64>(values, values + 4, .75), 8.0);
    require_true(ieee::is_nan(exclusive_quantile<f64>(values, values + 4, .1)));
    require_true(ieee::is_nan(exclusive_quantile<f64>(values, values + 4, 0.0)));
    require_true(ieee::is_nan(quantile<f64>(values, values + 4, ieee::qnan_v<f64>())));
    require(exclusive_quantile<f64>(values, values + 1, .5), values[0]);
    require_true(ieee::is_nan(exclusive_quantile<f64>(values, values + 1, .5001)));
    constexpr f64 largest = 0x1.fffffffffffffp1023;
    f64 signed_extremes[]{ -largest, largest }, largest_pair[]{ largest, largest };
    require(quantile<f64>(signed_extremes, signed_extremes + 2, .5), 0.0);
    require(exclusive_quantile<f64>(signed_extremes, signed_extremes + 2, .5), 0.0);
    require(median(largest_pair, largest_pair + 2), largest);
    f64 zeros[]{ -0.0, -0.0 };
    require(ieee::to_bits(median(zeros, zeros + 2)), u64{ 0x8000000000000000 });
  }
  end_test_case();

  test_case("ranking retains duplicate positions and reports a missing target");
  {
    constexpr f64 data[]{ 0, 10, 2, 2, 2, 7 };
    constexpr auto low = statistics::rank<f64>({ data, 6 }, 2, true);
    constexpr auto high = statistics::rank<f64>({ data, 6 }, 2);
    static_assert(low.first() == 2 && low.average() == 3 && low.matches == 3);
    static_assert(high.first() == 3 && high.average() == 4 && high.matches == 3);
    const auto missing = statistics::rank<f64>({ data, 6 }, 3);
    require(missing.first(), usize(0));
    require_true(ieee::is_nan(missing.average()));
  }
  end_test_case();

  test_case("geometric and harmonic means scale positive observations without intermediate overflow");
  {
    constexpr f64 ordinary[]{ 16, 1, 4 };
    static_assert(statistics::geometric_mean<f64>({ ordinary, 3 }) == 4);
    require_true(near(statistics::harmonic_mean<f64>({ ordinary, 3 }), 16.0 / 7));
    constexpr f64 balanced[]{ 0x1p996, 0x1p-996 };
    require(statistics::geometric_mean<f64>({ balanced, 2 }), f64(1));
    constexpr f64 largest = 0x1.fffffffffffffp1023, smallest = 0x1p-1074;
    constexpr f64 extremes[]{ smallest, largest }, large[]{ largest, largest }, small[]{ smallest, smallest };
    require_true(near(statistics::geometric_mean<f64>({ extremes, 2 }) * 0x1p25, 1.0));
    require(statistics::harmonic_mean<f64>({ extremes, 2 }), f64(0x1p-1073));
    require(statistics::geometric_mean<f64>({ large, 2 }), largest);
    require(statistics::harmonic_mean<f64>({ large, 2 }), largest);
    require(statistics::geometric_mean<f64>({ small, 2 }), smallest);
    require(statistics::harmonic_mean<f64>({ small, 2 }), smallest);
    const f64 invalid[]{ -0.0, -1.0, ieee::qnan_v<f64>(), ieee::inf_v<f64>(0) };
    for ( const auto &item : invalid ) {
      require_true(ieee::is_nan(statistics::geometric_mean<f64>({ &item, 1 })));
      require_true(ieee::is_nan(statistics::harmonic_mean<f64>({ &item, 1 })));
    }
    require_true(ieee::is_nan(statistics::geometric_mean<f64>({})) && ieee::is_nan(statistics::harmonic_mean<f64>({})));
  }
  end_test_case();

  test_case("cumsum / cumprod");
  {
    f64 in[4] = { 1, 2, 3, 4 };
    f64 out[4] = { 0 };
    cumsum<f64>(in, in + 4, out);
    require_true(near(out[0], 1.0));
    require_true(near(out[1], 3.0));
    require_true(near(out[2], 6.0));
    require_true(near(out[3], 10.0));

    f64 op[4] = { 0 };
    cumprod<f64>(in, in + 4, op);
    require_true(near(op[3], 24.0));
  }
  end_test_case();

  test_case("container overloads — vector<f64>");
  {
    micron::vector<f64> v(5, 0.0);
    for ( usize i = 0; i < 5; ++i ) v[i] = f64(i + 1);
    require_true(near(f64(sum(v)), 15.0));
    require_true(near(f64(micron::math::mean(v)), 3.0));
    require_true(near(micron::math::min(v), 1.0));
    require_true(near(micron::math::max(v), 5.0));
  }
  end_test_case();

  print("=== reduce ok ===");
  return 1;
}

__micron_math_precise_end
