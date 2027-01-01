//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/splines.hpp"
#include "../../src/std.hpp"
#include "../snowball/snowball.hpp"

namespace
{
using namespace micron;
using namespace micron::math;
using namespace micron::math::splines;

template<typename F, typename S>
bool
check_runs(S &s)
{
  alignas(64) F queries[224], storage[256];
  F *q = queries + 1;
  usize total = 0;
  q[total++] = F(-1);
  q[total++] = F(-0.0);
  q[total++] = F(0);
  for ( usize i = 0; i < 65; ++i ) q[total++] = F(1 + i / 3) / F(32);
  q[total++] = F(1);
  q[total++] = F(1.5);
  for ( usize i = 0; i < 32; ++i ) q[total++] = F(2);
  q[total++] = F(3);
  for ( usize i = 0; i < 64; ++i ) q[total++] = F(4) + F(i) / F(64);
  q[total++] = F(5);
  q[total++] = F(5);
  q[total++] = F(6);
  for ( auto mode : { extrap::error_value, extrap::linear_continue, extrap::clamp_to_endpoints } ) {
    s.mode = mode;
    F expected[224];
    for ( usize i = 0; i < total; ++i ) expected[i] = evaluate(s, q[i]);
    for ( usize n = 0; n <= total; ++n ) {
      F *out = storage + 1 + (n % (64 / sizeof(F)));
      out[-1] = -71;
      out[n] = 83;
      const auto matches = [&] {
        if ( out[-1] != -71 || out[n] != 83 ) return false;
        for ( usize i = 0; i < n; ++i )
          if ( out[i] != expected[i] ) return false;
        return true;
      };
      usize segment = 0;
      while ( n && segment < 4 && q[n - 1] > s.xs[segment + 1] ) ++segment;
      for ( usize i = 0; i < n; ++i ) out[i] = -71;
      s.last_hit = 93;
      evaluate_sorted(s, q, out, n);
      if ( !matches() || s.last_hit != (n ? segment : 93) ) return false;
      s.last_hit = 93;
      for ( usize i = 0; i < n; ++i ) out[i] = -71;
      evaluate(s, q, out, n);
      if ( !matches() || s.last_hit != (n ? segment : 93) ) return false;
      if constexpr ( requires { evaluate_streaming(s, q, out, n); } ) {
        for ( usize i = 0; i < n; ++i ) out[i] = -71;
        s.last_hit = 93;
        evaluate_streaming(s, q, out, n);
        if ( !matches() || s.last_hit != 93 ) return false;
      }
    }
  }
  return true;
}

template<typename F>
bool
check_sorted()
{
  const F x[]{ 0, 1, 2, 3, 4, 5 }, y[]{ 1, 3, -1, 5, 0, 2 };
  auto cubic = make_pchip<F>({ x, 6 }, { y, 6 });
  auto linear = make_linear<F>({ x, 6 }, { y, 6 });
  auto nearest = make_nearest<F>({ x, 6 }, { y, 6 });
  evaluate_sorted<F>(cubic, nullptr, nullptr, 0);
  evaluate_streaming<F>(linear, nullptr, nullptr, 0);
  if constexpr ( alignof(F) < sizeof(F) ) {
    struct alignas(64) buffer {
      u32 prefix;
      F values[32];
    } storage{};

    F queries[32];
    for ( usize i = 0; i < 32; ++i ) queries[i] = F(i + 1) / F(64);
    const auto check = [&](const auto &s) {
      evaluate_streaming(s, queries, storage.values, 32);
      for ( usize i = 0; i < 32; ++i )
        if ( storage.values[i] != evaluate(s, queries[i]) ) return false;
      return true;
    };
    if ( !check(cubic) || !check(linear) ) return false;
  }
  return check_runs<F>(cubic) && check_runs<F>(linear) && check_runs<F>(nearest);
}

template<typename F>
bool
check_derivatives()
{
  const F x[]{ 0, 1, 2, 3, 4, 5 }, y[]{ 1, 3, -1, 5, 0, 2 };
  const auto s = make_pchip<F>({ x, 6 }, { y, 6 });
  F q[96], output[98];
  usize count = 0;
  q[count++] = -1;
  q[count++] = 0;
  for ( usize i = 0; i < 17; ++i ) q[count++] = F(i + 1) / F(32);
  const usize repeated = count;
  for ( usize i = 0; i < 17; ++i ) q[count++] = F(1);
  for ( usize i = 0; i < 35; ++i ) q[count++] = F(1) + F(i + 1) / F(64);
  q[count++] = 3;
  q[count++] = 3;
  q[count++] = 4;
  q[count++] = 5;
  q[count++] = 6;
  q[count++] = 1;
  const auto check = [&](usize begin, usize length, u32 order, usize initial) {
    output[0] = -71;
    output[length + 1] = 83;
    for ( usize i = 1; i <= length; ++i ) output[i] = -71;
    s.last_hit = initial;
    derivative(s, q + begin, output + 1, length, order);
    const usize hit = s.last_hit;
    s.last_hit = initial;
    for ( usize i = 0; i < length; ++i )
      if ( output[i + 1] != derivative(s, q[begin + i], order) ) return false;
    return hit == s.last_hit && output[0] == -71 && output[length + 1] == 83;
  };
  for ( u32 order = 0; order <= 4; ++order ) {
    for ( usize n = 0; n <= count; ++n )
      if ( !check(0, n, order, usize(-1)) ) return false;
    for ( usize initial = 0; initial < 5; ++initial )
      if ( !check(repeated, 17, order, initial) || !check(repeated, 18, order, initial) ) return false;
  }
  return true;
}

#if defined(__micron_wasm_simd128) || defined(__micron_x86_fma) || defined(__micron_arch_arm64)
template<typename F>
bool
check_fused()
{
  u32 state = 0x5dc431b7;
  const auto next = [&] {
    state = state * 1664525u + 1013904223u;
    return F(i32(state)) * F(0x1p-30);
  };
  const auto same = [](F a, F b) { return ieee::to_bits(a) == ieee::to_bits(b) || (ieee::is_nan(a) && ieee::is_nan(b)); };
  F x[33], cubic[33], linear[33];
  for ( usize pass = 0; pass < 64; ++pass ) {
    poly_coeffs<F, 3> p{ { next(), next(), next(), next() } };
    for ( auto &q : x ) q = next();
    p[0] = -(p[1] * x[0]);
#if !defined(__micron_fast_math)
    x[3] = F(-0.0);
    x[4] = ieee::inf_v<F>();
    x[5] = ieee::qnan_v<F>();
    x[6] = ieee::from_bits<F>(1);
    x[7] = F(0x1p100);
#endif
    __spline_arch::cubic_horner_batch(p, F(0), x, cubic, 33);
    __spline_arch::linear_batch(F(0), p[0], p[1], x, linear, 33);
    for ( usize i = 0; i < 33; ++i ) {
      if ( !same(cubic[i], math::horner(p, x[i])) || !same(linear[i], math::fma<F>(p[1], x[i], p[0])) ) return false;
    }
    constexpr usize dimensions = 9;
    F coeff[4 * dimensions], packed[dimensions], curve[dimensions];
    for ( auto &v : coeff ) v = next();
    const F t = next();
    __spline_arch::curve_horner(coeff, coeff + dimensions, coeff + 2 * dimensions, coeff + 3 * dimensions, t, curve, dimensions);
    __spline_arch::packed_curve_horner(coeff, t, packed, dimensions);
    for ( usize i = 0; i < dimensions; ++i ) {
      const poly_coeffs<F, 3> axis{ { coeff[i], coeff[i + dimensions], coeff[i + 2 * dimensions], coeff[i + 3 * dimensions] } };
      if ( !same(curve[i], math::horner(axis, t)) || !same(packed[i], curve[i]) ) return false;
    }
  }
  return true;
}
#endif
}      // namespace

int
main()
{
  sb::test_case("sorted and streaming batches preserve endpoint policies, tails and cursor state");
  sb::require_true(check_sorted<f32>());
  sb::require_true(check_sorted<f64>());
  sb::end_test_case();

  sb::test_case("batched derivatives preserve right derivatives and scalar cursor updates at repeated knots");
  sb::require_true(check_derivatives<f32>());
  sb::require_true(check_derivatives<f64>());
  sb::end_test_case();

#if defined(__micron_wasm_simd128) || defined(__micron_x86_fma) || defined(__micron_arch_arm64)
  sb::test_case("packed multiply add matches fused rounding across mixed lanes");
  sb::require_true(check_fused<f32>());
  sb::require_true(check_fused<f64>());
  sb::end_test_case();
#endif
  return 1;
}
