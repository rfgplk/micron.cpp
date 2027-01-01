//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/splines.hpp"
#include "../snowball/snowball.hpp"

namespace
{
using namespace micron;
using namespace micron::math;
using namespace micron::math::splines;
using sb::require_true;
namespace bits = __impl_splines_bits;

template<typename F>
usize
scan(const F *xs, usize n, F q, usize last)
{
  if ( !(q > xs[0]) ) return 0;
  if ( !(q < xs[n - 1]) ) return n - 2;
  const usize i = last > n - 2 ? n - 2 : last;
  if ( xs[i] <= q && q <= xs[i + 1] ) return i;
  if ( i + 2 < n && xs[i + 1] <= q && q <= xs[i + 2] ) return i + 1;
  usize k = 0;
  while ( q >= xs[k + 1] ) ++k;
  return k;
}

template<typename F>
void
check_lookup()
{
  u64 state = 0xb47f910fa931bd83ULL;
  auto random = [&] {
    state = state * 6364136223846793005ULL + 1;
    return u32(state >> 32);
  };
  F data[262];
  for ( usize n = 2; n <= 260; ++n ) {
    F *xs = data + (n & 1);
    xs[0] = F(-100);
    for ( usize i = 1; i < n; ++i ) xs[i] = xs[i - 1] + F(1 + (random() & 31)) / F(8);
    bool ok = bits::is_sorted_nondecreasing(xs, n);
    for ( usize i = 0; i < n; ++i ) {
      const F q = xs[i];
      for ( usize index : { i, i - 1, i - 2, usize(-1), usize(random() % n) } ) {
        const usize expected = scan(xs, n, q, index);
        const usize found = bits::locate_segment(xs, n, q, index);
        ok &= found == expected && found == index;
      }
      if ( i ) {
        usize index = random() % n;
        const F t = (xs[i - 1] + xs[i]) * F(0.5);
        ok &= bits::locate_segment(xs, n, t, index) == i - 1 && index == i - 1;
        xs[i] = xs[i - 1];
        ok &= bits::is_sorted_nondecreasing(xs, n);
        xs[i] -= F(1);
        ok &= !bits::is_sorted_nondecreasing(xs, n);
        xs[i] = q;
      }
    }
    require_true(ok);
  }
  require_true(bits::is_sorted_nondecreasing<F>(nullptr, 0));
#if !defined(__micron_fast_math)
  for ( usize i = 0; i < 53; ++i ) {
    const F prev = data[i];
    data[i] = ieee::qnan_v<F>();
    require_true(!bits::is_sorted_nondecreasing(data, 53));
    data[i] = prev;
  }
#endif
}

template<typename S, typename F>
void
check_batch(S &s, const F *q)
{
  F out[103], ref[101];
  for ( u32 mode = 0; mode <= 2; ++mode ) {
    s.mode = static_cast<extrap>(mode);
    for ( usize n = 13; n <= 101; ++n ) {
      out[0] = out[n + 1] = F(-123);
      s.last_hit = usize(-1);
      for ( usize i = 0; i < n; ++i ) ref[i] = evaluate(s, q[i]);
      const usize last = s.last_hit;
      s.last_hit = usize(-1);
      evaluate(s, q, out + 1, n);
      bool ok = s.last_hit == last && out[0] == F(-123) && out[n + 1] == F(-123);
      for ( usize i = 0; i < n; ++i ) ok &= math::fabs(out[i + 1] - ref[i]) <= (sizeof(F) == 4 ? F(2e-6) : F(2e-14));
      require_true(ok);
    }
  }
}

template<typename F>
void
check_queries()
{
  constexpr usize n = 39;
  F x[n], y[n], q[101];
  for ( usize i = 0; i < n; ++i ) {
    x[i] = F(i * i + i) / F(16);
    y[i] = F((i * 13 + 19) % 31) / F(8);
  }
  for ( usize i = 0; i < 101; ++i ) {
    const usize k = (17 * i + 3) % (n - 1);
    q[i] = i % 5 == 0 ? x[k] : x[k] + (x[k + 1] - x[k]) * F(0.25);
  }
  q[2] = F(-1);
  q[4] = x[n - 1];
  q[7] = x[n - 1] + F(2);
  q[8] = x[0];
  q[11] = x[21] - F(0.125);
  q[12] = x[21];
  q[13] = x[22];
  auto linear = make_linear<F>({ x, n }, { y, n });
  auto nearest = make_nearest<F>({ x, n }, { y, n });
  auto cubic = make_cubic<F>({ x, n }, { y, n }, bc_kind::not_a_knot);
  check_batch(linear, q);
  check_batch(nearest, q);
  check_batch(cubic, q);
  auto quadratic = make_quadratic<F>({ x, n }, { y, n });
  auto quintic = make_quintic_hermite<F>({ x, n }, { y, n }, { y, n }, { y, n });
  auto fixed = [&](auto &s) {
    for ( u32 mode = 0; mode < 6; ++mode ) {
      s.mode = extension_mode(mode);
      F ref[101], out[101];
      s.last_hit = 5;
      for ( usize i = 0; i < 101; ++i ) ref[i] = evaluate(s, q[i]);
      const usize last = s.last_hit;
      s.last_hit = 5;
      evaluate(s, q, out, 101);
      bool ok = last == s.last_hit;
      for ( usize i = 0; i < 101; ++i )
        ok &= math::fabs(out[i] - ref[i]) <= (sizeof(F) == 4 ? F(5e-5) : F(1e-13)) * (F(1) + math::fabs(ref[i]));
      require_true(ok);
    }
    const auto anti = antiderivative_spline(to_power_basis(s));
    const F expected = evaluate(anti, F(17)) - evaluate(anti, F(-2));
    require_true(math::fabs(splines::integral(s, F(-2), F(17)) - expected) < (sizeof(F) == 4 ? F(1e-3) : F(1e-10)));
  };
  fixed(quadratic);
  fixed(quintic);
  for ( usize i = 0; i < 101; ++i ) q[i] = x[i / 3];
  fixed(quadratic);
  fixed(quintic);
}

template<typename F>
void
check_integrals()
{
  constexpr usize n = 19;
  F x[n], coeff[17 * (n - 1)];
  for ( usize i = 0; i < n; ++i ) x[i] = F(i) / F(8);
  for ( usize i = 0; i < 17 * (n - 1); ++i ) coeff[i] = F(int((i * 127 + 11) % 29) - 13) / F(7);
  for ( u32 degree = 0; degree <= 16; ++degree ) {
    const auto p = make_piecewise_polynomial<F>({ x, n }, { coeff, (degree + 1) * (n - 1) }, degree);
    const auto anti = antiderivative_spline(p);
    bool ok = true;
    for ( int i = -3; i <= 76; ++i ) {
      const F a = F(i) / F(32);
      const F b = F((i + 19) * 13 % 87 - 5) / F(32);
      const F expected = evaluate(anti, b) - evaluate(anti, a);
      const F value = splines::integral(p, a, b);
      ok &= math::fabs(value - expected) < (sizeof(F) == 4 ? F(2e-5) : F(2e-14));
    }
    require_true(ok);
    const auto high = derivative_spline(p, ~u32(0));
    require_true(high.degree == 0 && high.coeff.size() == n - 1 && high.coeff[0] == 0);
  }
}
}      // namespace

int
main()
{
  sb::test_case("spline lookup matches a linear scan across packet boundaries and stale cursors");
  check_lookup<f32>();
  check_lookup<f64>();
  sb::end_test_case();
  sb::test_case("unordered batches preserve scalar knot ties extrapolation and final cursor");
  check_queries<f32>();
  check_queries<f64>();
  sb::end_test_case();
  sb::test_case("piecewise integrals retain the materialized polynomial extension");
  check_integrals<f32>();
  check_integrals<f64>();
  sb::end_test_case();
  return 1;
}
