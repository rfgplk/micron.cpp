// math_blas1.cpp
// Snowball tests for math::blas::level1 — axpy/axpby/scal/asum/nrm2/iamax/dot/rotg/rot/sdsdot.

#include "../../src/math/blas/level1.hpp"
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
near(f64 a, f64 b, f64 eps = 1e-10)
{
  f64 d = a - b;
  return (d < 0 ? -d : d) < eps;
}

template<typename F>
static void
check_reductions()
{
  // independent integer oracle for signed strides and every vector tail
  F a[3 * 193 + 4], b[3 * 193 + 4];
  u32 state = 0x7d36c109u;
  auto sample = [&] {
    state = state * 1664525u + 1013904223u;
    return F(int(state >> 28) - 8);
  };
  for ( auto &v : a ) v = sample();
  for ( auto &v : b ) v = sample();
  for ( const int ix : { -3, 0, 1, 2 } )
    for ( const int iy : { -2, 1, 2 } ) {
      const auto *x = a + 1 + (ix < 0 ? 3 * 192 : 0);
      const auto *y = b + 3 + (iy < 0 ? 2 * 192 : 0);
      i64 dot = 0, squares = 0;
      for ( int n = 0; n <= 193; ++n ) {
        require_true(blas::level1::dot<F>(n, x, ix, y, iy) == F(dot));
        const double norm = double(blas::level1::nrm2<F>(n, x, ix));
        require_true(near(norm * norm, double(squares), sizeof(F) == 4 ? 0.001 : 1e-10));
        if ( n < 193 ) {
          const i64 xv = i64(x[n * ix]);
          dot += xv * i64(y[n * iy]);
          squares += xv * xv;
        }
      }
    }
}

int
main()
{
  print("=== BLAS L1 TESTS ===");

  test_case("axpy: y ← α·x + y");
  {
    f64 x[4] = { 1, 2, 3, 4 };
    f64 y[4] = { 10, 20, 30, 40 };
    blas::level1::axpy<f64>(2.0, x, x + 4, y);
    require_true(near(y[0], 12.0));
    require_true(near(y[1], 24.0));
    require_true(near(y[2], 36.0));
    require_true(near(y[3], 48.0));
  }
  end_test_case();

  test_case("axpby: y ← α·x + β·y");
  {
    f64 x[4] = { 1, 2, 3, 4 };
    f64 y[4] = { 10, 20, 30, 40 };
    blas::level1::axpby<f64>(4, 2.0, x, 1, 0.5, y, 1);
    require_true(near(y[0], 7.0));       // 5 + 2 = 7
    require_true(near(y[1], 14.0));      // 10 + 4
    require_true(near(y[2], 21.0));      // 15 + 6
    require_true(near(y[3], 28.0));      // 20 + 8
  }
  end_test_case();

  test_case("scal: x ← α·x");
  {
    f64 x[3] = { 1, 2, 3 };
    blas::level1::scal<f64>(0.5, x, x + 3);
    require_true(near(x[0], 0.5));
    require_true(near(x[1], 1.0));
    require_true(near(x[2], 1.5));
  }
  end_test_case();

  test_case("dot and norm signed strides and tails");
  check_reductions<f32>();
  check_reductions<f64>();
  end_test_case();

  test_case("single precision reductions across long blocks");
  {
    constexpr usize n = 1u << 22;
    static f32 x[n];
    u32 state = 0x7d36c109u;
    i64 squares = 0;
    for ( usize i = 0; i < n; ++i ) {
      state = state * 1664525u + 1013904223u;
      const i64 v = int(state >> 22) - 512;
      squares += v * v;
      x[i] = f32(v) / 1024;
    }
    const double norm = double(blas::level1::nrm2<f32>(x, x + n));
    require_true(near(norm * norm, double(squares) / 0x1p20, 0.05));
    for ( usize i = 0; i < 8300; ++i ) x[i] = f32(int(i % 7) - 3);
    int expected = 0;
    for ( usize i = 0; i < 8299; ++i ) {
      expected += int(x[i]) * int(x[i + 1]);
      if ( i >= 4088 && (i < 4170 || i > 8180) ) require_true(blas::level1::dot<f32>(x, x + i + 1, x + 1) == f32(expected));
    }
  }
  end_test_case();

  test_case("norm preserves range and handles exceptional values");
  {
    f64 v[1031]{};
    v[1025] = 3 * 0x1p900;
    v[1028] = -4 * 0x1p900;
    require_true(blas::level1::nrm2<f64>(v, v + 1031) == 5 * 0x1p900);
    require_true(blas::level1::nrm2<f64>(2, v + 1028, -3) == 5 * 0x1p900);
    v[1025] = 3 * 0x1p-900;
    v[1028] = -4 * 0x1p-900;
    require_true(blas::level1::nrm2<f64>(v, v + 1031) == 5 * 0x1p-900);
    v[1025] = v[1028] = f64(__builtin_inf());
    require_true(ieee::is_inf(blas::level1::nrm2<f64>(v, v + 1031)));
    v[1028] = ieee::qnan_v<f64>();
    require_true(ieee::is_nan(blas::level1::nrm2<f64>(v, v + 1031)));
    for ( const f32 scale : { f32(0x1p-120f), f32(0x1p120f) } ) {
      const f32 a[] = { 3 * scale, 0, -4 * scale };
      require_true(blas::level1::nrm2<f32>(a, a + 3) == 5 * scale);
      require_true(blas::level1::nrm2<f32>(2, a, 2) == 5 * scale);
    }
  }
  end_test_case();

  test_case("asum / nrm2");
  {
    f64 v[4] = { 1, -2, 3, -4 };
    require_true(near(blas::level1::asum<f64>(v, v + 4), 10.0));
    require_true(near(blas::level1::nrm2<f64>(v, v + 4), 5.477225575051661, 1e-10));

    // Overflow safety: nrm2 should not overflow even at extreme magnitudes.
    f64 huge[2] = { 1e200, 1e200 };
    require_true(near(blas::level1::nrm2<f64>(huge, huge + 2), 1.4142135623730951e200, 1e190));
  }
  end_test_case();

  test_case("iamax / iamin");
  {
    f64 v[5] = { 1, -3, 2, -4, 0 };
    require(usize(blas::level1::iamax<f64>(v, v + 5)), usize(3));      // |v[3]| = 4
    require(usize(blas::level1::iamin<f64>(v, v + 5)), usize(4));      // |v[4]| = 0
  }
  end_test_case();

  test_case("dot / dot_kahan");
  {
    f64 x[3] = { 1, 2, 3 };
    f64 y[3] = { 4, 5, 6 };
    require_true(near(blas::level1::dot<f64>(x, x + 3, y), 32.0));      // 4+10+18

    f64 a[3] = { 1e10, 1.0, -1e10 };
    f64 b[3] = { 1.0, 1.0, 1.0 };
    require_true(near(blas::level1::dot_kahan<f64>(a, a + 3, b), 1.0, 1e-6));
  }
  end_test_case();

  test_case("sdsdot: f32 dot with f64 accumulator");
  {
    f32 x[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
    f32 y[4] = { 5.0f, 6.0f, 7.0f, 8.0f };
    f32 r = blas::level1::sdsdot(4, 0.5f, x, 1, y, 1);
    require_true(near(f64(r), 70.5, 1e-4));      // 0.5 + 5 + 12 + 21 + 32
  }
  end_test_case();

  test_case("strided axpy/dot via inc != 1");
  {
    f64 x[6] = { 1, 9, 2, 9, 3, 9 };         // values at incx=2 are {1,2,3}
    f64 y[6] = { 10, 8, 20, 8, 30, 8 };      // values at incy=2 are {10,20,30}
    blas::level1::axpy<f64>(3, 2.0, x, 2, y, 2);
    require_true(near(y[0], 12.0));
    require_true(near(y[2], 24.0));
    require_true(near(y[4], 36.0));
    require_true(near(y[1], 8.0));      // untouched
    require_true(near(blas::level1::dot<f64>(3, x, 2, y, 2), 12 + 48 + 108));
  }
  end_test_case();

  test_case("rotg + rot: Givens rotation kills b");
  {
    f64 a = 3.0, b = 4.0, c, s;
    blas::level1::rotg<f64>(a, b, c, s);
    require_true(near(a, 5.0, 1e-12));      // r = sqrt(9+16) = 5
    // Apply to 1-element vectors x={3}, y={4} — should produce x={5}, y≈0
    f64 xs[1] = { 3.0 };
    f64 ys[1] = { 4.0 };
    blas::level1::rot<f64>(1, xs, 1, ys, 1, c, s);
    require_true(near(xs[0], 5.0, 1e-12));
    require_true(near(ys[0], 0.0, 1e-12));
  }
  end_test_case();

  test_case("binary64 vector views agree with integer models across every packed tail and starting alignment");
  {
    alignas(64) f64 left[144], right[144], output[144];
    u32 seed = 0x7de2c345;
    const auto sample = [&] {
      seed = seed * 1664525u + 1013904223u;
      return i32((seed >> 8) % 31u) - 15;
    };
    for ( usize offset = 1; offset <= 8; ++offset )
      for ( usize count = 1; count <= 129; ++count ) {
        quants::vec_view<f64> x{ left + offset, count }, y{ right + 9 - offset, count }, z{ output + offset, count };
        output[offset - 1] = -83;
        output[offset + count] = 92;
        i64 dot = 0, abs_sum = 0, squares = 0;
        usize largest = 0, smallest = 0;
        i32 low = 16, high = -1;
        for ( usize i = 0; i < count; ++i ) {
          const auto a = sample(), b = sample();
          x[i] = f64(a);
          y[i] = f64(b);
          const auto magnitude = a < 0 ? -a : a;
          dot += a * b;
          abs_sum += magnitude;
          squares += a * a;
          if ( magnitude < low ) {
            low = magnitude;
            smallest = i;
          }
          if ( magnitude > high ) {
            high = magnitude;
            largest = i;
          }
        }
        require_true(blas::level1::iamax<f64>(x) == largest && blas::level1::iamin<f64>(x) == smallest);
        require_true(blas::level1::asum<f64>(x) == f64(abs_sum) && blas::level1::dot<f64>(x, y) == f64(dot));
        const auto stable = blas::level1::nrm2<f64>(x), fast = blas::level1::nrm2_fast<f64>(x);
        require_true(near(stable * stable, f64(squares), 1e-8) && near(fast * fast, f64(squares), 1e-8));
        blas::level1::copy<f64>(y, z);
        blas::level1::axpby<f64>(2, x, -1, z);
        for ( usize i = 0; i < count; ++i ) require_true(z[i] == 2 * x[i] - y[i]);
        blas::level1::scal<f64>(-1, z);
        blas::level1::axpy<f64>(2, x, z);
        for ( usize i = 0; i < count; ++i ) require_true(z[i] == y[i]);
        require_true(output[offset - 1] == -83 && output[offset + count] == 92);
      }
  }
  end_test_case();

  test_case("rotg handles finite lengths near the largest exponent and preserves a subnormal direction");
  {
    f64 a = 0x1.8p1023, b = 0x1p1023, c, s;
    blas::level1::rotg(a, b, c, s);
    require_true(ieee::is_finite(a) && near(a * 0x1p-1022, 3.605551275463989));
    require_true(near(c * c + s * s, 1) && near(c, s * 1.5));
    a = b = 0x1p-1074;
    blas::level1::rotg(a, b, c, s);
    require_true(near(c, 0.7071067811865475) && c == s);
  }
  end_test_case();

  test_case("rotmg scales both rows repeatedly, annihilates y and refuses overflow");
  {
    for ( const f64 scale : { f64(0x1p-200), f64(1), f64(0x1p200) } )
      for ( const f64 x : { f64(0.5), f64(2) } ) {
        f64 d1 = scale, d2 = scale, x1 = x, param[5]{};
        blas::level1::rotmg<f64>(d1, d2, x1, 1, param);
        require_true(param[0] == (scale == 1 ? (x > 1 ? 0 : 1) : -1));
        f64 xs[]{ x, 101 }, ys[]{ 1, 102 };
        blas::level1::rotm<f64>(1, xs, 2, ys, 2, param);
        require_true(near(xs[0] / x1, 1) && ys[0] == 0 && xs[1] == 101 && ys[1] == 102);
        require_true(near((d1 * x1) * x1 / scale, x * x + 1));
      }
    f64 d1 = 0x1p1022, d2 = -0x1.ffp1021, x1 = 1, param[5]{};
    blas::level1::rotmg<f64>(d1, d2, x1, 1, param);
    require_true(ieee::is_nan(param[0]));
    d1 = 1;
    d2 = 2;
    x1 = 3;
    blas::level1::rotmg<f64>(d1, d2, x1, 0, param);
    require_true(param[0] == -2 && d1 == 1 && d2 == 2 && x1 == 3);
  }
  end_test_case();

  test_case("vec_view + container overloads");
  {
    micron::vector<f64> x(3, 0.0);
    micron::vector<f64> y(3, 0.0);
    x[0] = 1;
    x[1] = 2;
    x[2] = 3;
    y[0] = 4;
    y[1] = 5;
    y[2] = 6;
    require_true(near(blas::level1::dot(x, y), 32.0));
    require_true(near(blas::level1::asum(x), 6.0));
    require_true(near(blas::level1::nrm2(y), 8.774964387392123, 1e-10));

    quants::vec_view<f64> vx = quants::vec_view<f64>::from(x);
    quants::vec_view<f64> vy = quants::vec_view<f64>::from(y);
    require_true(near(blas::level1::dot<f64>(vx, vy), 32.0));
    blas::level1::axpy<f64>(2.0, vx, vy);
    require_true(near(y[0], 6.0));       // 4 + 2*1
    require_true(near(y[1], 9.0));       // 5 + 2*2
    require_true(near(y[2], 12.0));      // 6 + 2*3
  }
  end_test_case();

  print("=== blas L1 ok ===");
  return 1;
}
