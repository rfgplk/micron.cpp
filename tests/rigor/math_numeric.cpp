// math_numeric.cpp
// Snowball tests for math::numeric — polyval/diff/gradient/interp/conv/lcm/...

#include "../../src/math/numeric.hpp"
#include "../../src/std.hpp"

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

int
main()
{
  print("=== NUMERIC TESTS ===");

  test_case("bounded integer powers honor arbitrary maxima and decimal lengths include the signed minimum");
  {
    static_assert(digits(-9223372036854775807ll - 1) == 19);
    static_assert(bounded_power(0, 0, 1).value == 1 && bounded_power(0, 0, 0).overflow);
    static_assert(bounded_power(2, 63, ~u64(0)).value == u64(1) << 63);
    static_assert(bounded_power(2, 64, ~u64(0)).overflow && bounded_power(~u64(0), 2, ~u64(0)).overflow);
    require(digits(i32(-2147483647 - 1)) == 10 && digits(i8(-128)) == 3 && digits(u64(0)) == 1);
    require(bounded_power(0, ~u64(0), 0).value == 0 && !bounded_power(0, ~u64(0), 0).overflow);
    require(bounded_power(1, ~u64(0), 1).value == 1 && bounded_power(1, ~u64(0), 0).overflow);
    for ( u64 x = 0; x <= 260; ++x ) {
      u64 expected = 1;
      for ( u64 p = 0; p <= 64; ++p ) {
        const auto exact = bounded_power(x, p, expected);
        require(!exact.overflow && exact.value == expected);
        if ( expected ) require(bounded_power(x, p, expected - 1).overflow);
        if ( x && expected > ~u64(0) / x ) {
          require(bounded_power(x, p + 1, ~u64(0)).overflow);
          break;
        }
        expected *= x;
      }
    }
  }
  end_test_case();

  test_case("fabsmax compares magnitudes and clears the sign of zero");
  {
    require(fabsmax(f32(-5), f32(3)) == f32(5));
    require(fabsmax(f64(3), f64(-5)) == f64(5));
    require(ieee::to_bits(fabsmax(f32(-0.), f32(-0.))) == 0);
    require(ieee::to_bits(fabsmax(f64(-0x1p-1074), f64(0))) == 1);
  }
  end_test_case();

  test_case("polyval — Horner");
  {
    // p(x) = 2 + 3x + x²
    f64 c[3] = { 2.0, 3.0, 1.0 };
    require_true(near(polyval<f64>(c, 3, 0.0), 2.0));
    require_true(near(polyval<f64>(c, 3, 1.0), 6.0));
    require_true(near(polyval<f64>(c, 3, 2.0), 12.0));
  }
  end_test_case();

  test_case("diff");
  {
    f64 in[5] = { 1, 4, 9, 16, 25 };
    f64 out[4] = { 0 };
    diff<f64>(in, 5, out);
    require_true(near(out[0], 3.0));
    require_true(near(out[1], 5.0));
    require_true(near(out[2], 7.0));
    require_true(near(out[3], 9.0));
  }
  end_test_case();

  test_case("gradient — uniform");
  {
    f64 y[5] = { 1, 2, 4, 7, 11 };
    f64 g[5] = { 0 };
    gradient<f64>(y, 5, g);
    require_true(near(g[0], 1.0));      // forward
    require_true(near(g[1], 1.5));      // central (4-1)/2
    require_true(near(g[2], 2.5));      // (7-2)/2
    require_true(near(g[3], 3.5));      // (11-4)/2
    require_true(near(g[4], 4.0));      // backward
  }
  end_test_case();

  test_case("interp — linear");
  {
    f64 x[4] = { 0, 1, 2, 3 };
    f64 y[4] = { 0, 10, 30, 60 };
    require_true(near(interp<f64>(0.5, x, y, 4), 5.0));
    require_true(near(interp<f64>(1.5, x, y, 4), 20.0));
    require_true(near(interp<f64>(2.5, x, y, 4), 45.0));
    // Clamps at endpoints.
    require_true(near(interp<f64>(-1.0, x, y, 4), 0.0));
    require_true(near(interp<f64>(10.0, x, y, 4), 60.0));
  }
  end_test_case();

  test_case("convolve — box ⨯ box");
  {
    f64 a[3] = { 1, 1, 1 };
    f64 b[3] = { 1, 1, 1 };
    f64 out[5] = { 0 };
    convolve<f64>(a, 3, b, 3, out);
    require_true(near(out[0], 1.0));
    require_true(near(out[1], 2.0));
    require_true(near(out[2], 3.0));
    require_true(near(out[3], 2.0));
    require_true(near(out[4], 1.0));
  }
  end_test_case();

  test_case("lcm / divmod");
  {
    require(lcm<int>(4, 6), 12);
    require(lcm<int>(7, 5), 35);
    require(lcm<int>(0, 5), 0);

    auto dm = divmod<int>(7, 3);
    require(dm.quot, 2);
    require(dm.rem, 1);

    auto dm2 = divmod<int>(-7, 3);
    require(dm2.quot, -3);
    require(dm2.rem, 2);
  }
  end_test_case();

  test_case("bounded least common multiples and floating factorials");
  {
    static_assert(bounded_lcm<u64>(12, 18, 36).value == 36 && bounded_lcm<u64>(12, 18, 35).overflow);
    static_assert(factorial<f64>(0) == 1 && factorial<f64>(6) == 720);
    for ( u64 a = 0; a <= 48; ++a )
      for ( u64 b = 0; b <= 48; ++b ) {
        u64 expected = 0;
        if ( a && b ) {
          expected = a;
          while ( expected % b ) expected += a;
        }
        const auto result = bounded_lcm(a, b, expected);
        require(!result.overflow && result.value == expected);
        if ( expected ) require(bounded_lcm(a, b, expected - 1).overflow);
      }
    constexpr u64 maximum = ~u64(0);
    require(bounded_lcm(maximum, maximum, maximum).value == maximum);
    require(bounded_lcm(maximum, maximum - 1, maximum).overflow && bounded_lcm<u64>(0, maximum, 0).value == 0);
    require(factorial<f64>(21) == 51090942171709440000.0 && near(factorial<f64>(170) / 7.257415615307999e306, 1, 2e-15));
    require(!ieee::is_finite(factorial<f64>(171)) && !ieee::is_finite(factorial<f32>(35)));
  }
  end_test_case();

  test_case("factorial / comb / perm");
  {
    require(u64(factorial<u64>(0)), u64(1));
    require(u64(factorial<u64>(5)), u64(120));
    require(u64(factorial<u64>(10)), u64(3628800));

    require(u64(comb<u64>(5, 2)), u64(10));
    require(u64(comb<u64>(10, 5)), u64(252));
    require(u64(comb<u64>(5, 0)), u64(1));
    require(u64(comb<u64>(5, 6)), u64(0));

    require(u64(perm<u64>(5, 3)), u64(60));
  }
  end_test_case();

  test_case("bincount / digitize");
  {
    int x[8] = { 0, 1, 1, 2, 2, 2, 3, 0 };
    u64 cnt[5] = { 0 };
    bincount<int>(x, 8, cnt, 5);
    require(u64(cnt[0]), u64(2));
    require(u64(cnt[1]), u64(2));
    require(u64(cnt[2]), u64(3));
    require(u64(cnt[3]), u64(1));
    require(u64(cnt[4]), u64(0));

    f64 edges[3] = { 0.0, 1.0, 2.0 };
    require(usize(digitize<f64>(-0.5, edges, 3)), usize(0));
    require(usize(digitize<f64>(0.5, edges, 3)), usize(1));
    require(usize(digitize<f64>(1.5, edges, 3)), usize(2));
    require(usize(digitize<f64>(2.5, edges, 3)), usize(3));
  }
  end_test_case();

  test_case("checked combinations and permutations agree with Pascal rows and counting by products");
  {
    constexpr u64 maximum = ~u64(0);
    static_assert(bounded_comb(67, 33, maximum).value == 14226520737620288370ull);
    static_assert(bounded_comb(68, 34, maximum).overflow && bounded_comb(maximum, maximum - 1, maximum).value == maximum);
    static_assert(bounded_perm(0, 0, 1).value == 1 && bounded_perm(1, 0, 0).overflow);
    static_assert(bounded_double_factorial(33, maximum).value == 6332659870762850625ull);
    u64 row[68]{ 1 };
    for ( u64 n = 0; n < 68; ++n ) {
      for ( u64 k = 0; k <= n; ++k ) {
        const auto result = bounded_comb(n, k, row[k]);
        require(!result.overflow && result.value == row[k] && bounded_comb(n, k, row[k] - 1).overflow);
      }
      if ( n < 67 )
        for ( u64 k = n + 1; k; --k ) row[k] += row[k - 1];
    }
    for ( u64 n = 0; n <= 20; ++n ) {
      u64 product = 1;
      for ( u64 k = 0; k <= n; ++k ) {
        if ( k ) product *= n - k + 1;
        const auto result = bounded_perm(n, k, product);
        require(result.value == product && !result.overflow && bounded_perm(n, k, product - 1).overflow);
      }
      require(bounded_perm(n, n + 1, 0).value == 0 && bounded_comb(n, n + 1, 0).value == 0);
      require(bounded_double_factorial(n, maximum).value == double_factorial<u64>(int(n)));
    }
    require(bounded_double_factorial(34, maximum).overflow && bounded_perm(maximum, 2, maximum).overflow);
  }
  end_test_case();

  test_case("binary64 counts agree with exact Pascal rows and stay finite beyond integer factorial limits");
  {
    constexpr u64 maximum = ~u64(0);
    static_assert(combinations(0, 0) == 1 && combinations(2, 3) == 0 && combinations(4, 3) == 4);
    static_assert(permutations(6, 3) == 120 && permutations(3, 5) == 0 && permutations_with_repetition(2, 12) == 4096);
    static_assert(combinations_with_repetition(0, 0) == 1 && combinations_with_repetition(0, 1) == 0);
    static_assert(combinations_with_repetition(2, maximum) == 0x1p64 && permutations_with_repetition(1, maximum) == 1);
    static_assert(permutations_with_repetition(0, maximum) == 0);
    for ( u64 n = 0; n <= 10; ++n ) {
      u64 power = 1;
      for ( u64 k = 0; k <= 16; ++k ) {
        require(permutations_with_repetition(n, k) == f64(power));
        power *= n;
      }
    }
    static_assert(double_factorial_real(9) == 945 && multinomial(nullptr, 0) == 1);
    u64 row[68]{ 1 };
    for ( u64 n = 0; n <= 67; ++n ) {
      u64 product = 1;
      for ( u64 k = 0; k <= n; ++k ) {
        require(combinations(n, k) == f64(row[k]));
        if ( k < n ) require(combinations_with_repetition(n - k + 1, k) == f64(row[k]));
        if ( n <= 20 ) {
          if ( k ) product *= n - k + 1;
          require(permutations(n, k) == f64(product));
        }
      }
      if ( n < 67 )
        for ( u64 i = n + 1; i; --i ) row[i] += row[i - 1];
    }
    const u64 sizes[]{ 2, 0, 3, 4 }, overflow[]{ maximum, 1 };
    require(multinomial(sizes, 4) == 1260 && ieee::is_nan(multinomial(overflow, 2)) && ieee::is_nan(multinomial(nullptr, 1)));
    require(near(combinations(1000, 500) / 2.7028824094543655e299, 1));
    require(near(permutations(170, 170) / 7.257415615307999e306, 1));
    require(ieee::is_finite(combinations(1029, 514)) && !ieee::is_finite(combinations(1030, 515)));
    require(ieee::is_finite(double_factorial_real(300)) && !ieee::is_finite(double_factorial_real(301)));
    require(!ieee::is_finite(combinations(maximum, maximum / 2)) && !ieee::is_finite(permutations(maximum, maximum)));
    require(!ieee::is_finite(double_factorial_real(maximum)) && !ieee::is_finite(combinations_with_repetition(maximum, maximum)));
    require(!ieee::is_finite(permutations_with_repetition(2, 1024)) && permutations_with_repetition(0, 0) == 1);
  }
  end_test_case();

  test_case("histograms ignore outliers and keep extreme widths, index sizes and NaNs bounded");
  {
    const i64 ids[]{ -1, 0, 4294967296ll, 4294967297ll, 1, 1, 2 };
    u64 bins[5]{ 0, 0, 0, 0, 11 };
    bincount(ids, 7, bins, 2);
    require(bins[0] == 1 && bins[1] == 2);
    constexpr auto smallest = __builtin_bit_cast(f64, u64(1));
    constexpr auto large = __builtin_bit_cast(f64, u64(0x7fefffffffffffffull));
    constexpr auto missing = __builtin_bit_cast(f64, u64(0x7ff8000000000000ull));
    const f64 small[]{ 0, -smallest, smallest, smallest, smallest * 2, missing };
    histogram<f64>(small, 6, 0., smallest * 2, bins, 2);
    require(bins[0] == 1 && bins[1] == 2);
    const f64 data[]{ -large, -large / 2, 0, large / 2, large, missing };
    histogram<f64>(data, 6, -large, large, bins, 4);
    require(bins[0] == 1 && bins[1] == 1 && bins[2] == 1 && bins[3] == 1 && bins[4] == 11);
    histogram<f64>(data, 6, missing, large, bins, 2);
    require(!bins[0] && !bins[1] && bins[2] == 1);
    const f64 x[]{ -large, 0, large }, y[]{ large, 0, -large }, ends[]{ -large, large };
    f64 slopes[3]{};
    gradient<f64>(x, y, 3, slopes);
    require(slopes[0] == -1 && slopes[1] == -1 && slopes[2] == -1);
    gradient<f64>(y, 3, slopes);
    require(slopes[1] == -large);
    require(interp<f64>(0, ends, ends, 2), 0.);
    require(interp<f64>(-large / 2, ends, ends, 2), -large / 2);
    require(interp<f64>(large / 2, ends, ends, 2), large / 2);
  }
  end_test_case();

  test_case("empty and overflowing convolutions do not write and correlation reverses the second operand");
  {
    const f64 a[]{ 2, 4, 3 }, b[]{ 2, 1 };
    f64 output[]{ 1, 2, 3, 4, 5 };
    convolve<f64>(nullptr, 0, nullptr, 0, output);
    correlate<f64>(a, 3, nullptr, 0, output);
    convolve<f64>(a, ~usize(0), b, 2, output);
    correlate<f64>(a, ~usize(0), b, 2, output);
    require(output[0] == 1 && output[1] == 2 && output[2] == 3 && output[3] == 4 && output[4] == 5);
    correlate<f64>(a, 3, b, 2, output);
    require(output[0] == 2 && output[1] == 8 && output[2] == 11 && output[3] == 6 && output[4] == 5);
  }
  end_test_case();

  print("=== numeric ok ===");
  return 1;
}
