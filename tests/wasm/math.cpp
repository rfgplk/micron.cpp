// Copyright (c) 2026- David Lucius Severus
// Distributed under the Boost Software License, Version 1.0.
// See accompanying file LICENSE_1_0.txt or http://www.boost.org/LICENSE_1_0.txt
#include "../../src/bits/wasm/math/special.hpp"
#include "../../src/math/mk.hpp"
#include "../../src/simd/simd.hpp"
namespace w = micron::wasm::math;
using U = unsigned __int128;
static U operands[4]{};
static_assert(micron::math::fma(0x1.0000000000000000000000000001p0L, 0x1.fffffffffffffffffffffffffffep-1L, -1.L) == -0x1p-224L);
static_assert(micron::math::fma(0x1.000002p0f, 0x1.fffffcp-1f, -1.f) == -0x1p-46f);
static_assert(micron::math::fma(0x1.0000000000001p0, 0x1.ffffffffffffep-1, -1.) == -0x1p-104);

extern "C" __attribute__((export_name("math_buffer"))) U *
math_buffer()
{
  return operands;
}

extern "C" __attribute__((export_name("math_probe"))) void
math_probe(unsigned op)
{
  const long double a = w::from<long double>(operands[0]), b = w::from<long double>(operands[1]);
  long double r;
  switch ( op ) {
  case 0:
    r = w::exp(a);
    break;
  case 1:
    r = w::exp2(a);
    break;
  case 2:
    r = w::expm1(a);
    break;
  case 3:
    r = w::log(a);
    break;
  case 4:
    r = w::log2(a);
    break;
  case 5:
    r = w::log1p(a);
    break;
  case 6:
    r = w::sin(a);
    break;
  case 7:
    r = w::cos(a);
    break;
  case 8:
    r = w::tan(a);
    break;
  case 9:
    r = w::atan(a);
    break;
  case 10:
    r = w::asin(a);
    break;
  case 11:
    r = w::acos(a);
    break;
  case 12:
    r = w::sinh(a);
    break;
  case 13:
    r = w::cosh(a);
    break;
  case 14:
    r = w::tanh(a);
    break;
  case 15:
    r = w::asinh(a);
    break;
  case 16:
    r = w::acosh(a);
    break;
  case 17:
    r = w::atanh(a);
    break;
  case 18:
    r = w::cbrt(a);
    break;
  case 19:
    r = w::pow(a, b);
    break;
  case 20:
    r = w::hypot(a, b);
    break;
  case 21:
    r = w::atan2(a, b);
    break;
  case 22:
    r = w::erf(a);
    break;
  case 23:
    r = w::erfc(a);
    break;
  case 24:
    r = w::tgamma(a);
    break;
  case 25:
    r = w::lgamma(a);
    break;
  case 26:
    r = w::j0(a);
    break;
  case 27:
    r = w::j1(a);
    break;
  case 28:
    r = w::y0(a);
    break;
  case 29:
    r = w::y1(a);
    break;
  default:
    r = a;
    break;
  }
  operands[2] = w::bits(r);
}

template<typename V>
static bool
check_packed()
{
  namespace mk = micron::math::mk;
  namespace simd = micron::simd;
  using F = mk::elem_t<V>;
  simd::__wasm_lanes<F, mk::lanes_v<V>> a{};
  for ( unsigned i = 0; i < mk::lanes_v<V>; ++i ) a.lane[i] = F(i) * F(0.25);
  a.lane[0] = F(-0.0);
  a.lane[1] = w::from<F>(w::format<F>::infinity);
  const V x = simd::__wasm_pack<V>(a);
  V s, c;
  mk::trig::sincos(x, s, c);
  const auto sn = simd::__wasm_unpack<F>(s), cs = simd::__wasm_unpack<F>(c);
  if ( w::bits(sn.lane[0]) != w::bits(F(-0.0)) || cs.lane[0] != F(1) ) return false;
  if ( !w::isnan(sn.lane[1]) || !w::isnan(cs.lane[1]) ) return false;
  const auto logs = simd::__wasm_unpack<F>(simd::mask_log2(x, 0xfffc, mk::exp2(x)));
  if ( !w::isinf(logs.lane[1]) || w::bits(logs.lane[0]) != w::bits(F(-0.0)) ) return false;
  constexpr F tolerance = sizeof(F) == 4 ? F(0x1p-20) : F(0x1p-48);
  for ( unsigned i = 2; i < mk::lanes_v<V>; ++i ) {
    if ( !(w::abs(sn.lane[i] - mk::trig::sin(a.lane[i])) <= tolerance) ) return false;
    if ( !(w::abs(cs.lane[i] - mk::trig::cos(a.lane[i])) <= tolerance) ) return false;
    if ( !(w::abs(logs.lane[i] - a.lane[i]) <= tolerance) ) return false;
  }
  return true;
}

template<typename F>
static bool
check_exponents()
{
  using T = w::format<F>;
  for ( int e = 1 - T::bias - int(T::mantissa); e <= T::bias; ++e ) {
    int k;
    const F x = w::scalbn(F(-1), e);
    if ( w::frexp(x, &k) != F(-0.5) || k != e + 1 ) return false;
  }
  volatile F half = F(0.5);
  return w::bits(w::nearest(F(-half))) == T::sign && w::nearest(F(2) + half) == F(2) && w::nearest(F(1) + half) == F(2);
}

int
main()
{
  if ( !check_exponents<float>() || !check_exponents<double>() ) return 6;
  if ( !check_packed<micron::simd::f256>() || !check_packed<micron::simd::d512>() ) return 6;
  if ( micron::math::fsqrt(0x1p10000L) != 0x1p5000L ) return 6;
  if ( micron::math::mkbits::round_ns::trunc(0x1.0000000000000000000000000001p60L) != 0x1p60L ) return 6;
  const auto large = micron::math::mkbits::exp_ns::exp(10000.L);
  if ( !(large > 0x1p10000L) || w::isinf(large) ) return 6;
  if ( micron::math::logf128(0x1p10000L) < 6931.L ) return 6;
  if ( micron::math::mk::trig::sin(0x1p-1000L) != 0x1p-1000L ) return 6;
  if ( micron::math::mk::exp_ns::exp(10000.L) != large ) return 6;
  micron::simd::zdouble v(4.0);
  auto roots = micron::math::mk::sqrt(micron::simd::d512(v));
  if ( micron::simd::zdouble(roots)[7] != 2.0 ) return 6;
  if ( w::exp2(-16494.L) != w::from<long double>(1) ) return 6;
  return 1;
}
