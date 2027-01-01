//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/mk.hpp"
#include "../../src/math/trig.hpp"

namespace m = micron::math;
namespace w = micron::wasm::math;
namespace s = micron::simd;

static_assert(m::arch::has_fsqrt);
static_assert(m::sqrt(0x1p12000L) == 0x1p6000L);
static_assert(m::mk::pow_ns::sqrt(0x1p-149f) == 0x1.6a09e6p-75f);
static_assert(m::mk::pow_ns::rsqrt(0x1p-1074) == 0x1p537);
static_assert(w::bits(m::sqrt(-0.0)) == w::format<double>::sign);

// keep each instruction visible in the linked module
extern "C" __attribute__((export_name("root32"))) float
root32(float x)
{
  return m::fsqrt(x);
}

extern "C" __attribute__((export_name("root64"))) double
root64(double x)
{
  return m::sqrt(x);
}

extern "C" __attribute__((export_name("roots32"))) void
roots32(s::f128 *dst, const s::f128 *src)
{
  *dst = m::mk::sqrt(*src);
}

extern "C" __attribute__((export_name("roots64"))) void
roots64(s::d128 *dst, const s::d128 *src)
{
  *dst = m::mk::pow_ns::sqrt(*src);
}

template<typename V>
static bool
packet()
{
  using F = m::mk::elem_t<V>;
  using T = w::format<F>;
  constexpr usize count = m::mk::lanes_v<V>;
  constexpr F tiny = w::from<F>(1);
  constexpr F inf = w::from<F>(T::infinity);
  constexpr F nan = w::nan<F>();
  constexpr F values[] = { F(-0.0), F(0), F(4), F(-1), inf, nan, tiny, F(2) };
  constexpr F expected[] = { F(-0.0), F(0), F(2), nan, inf, nan, w::sqrt(tiny), w::sqrt(F(2)) };
  for ( usize offset = 0; offset < 8; ++offset ) {
    s::__wasm_lanes<F, count> input{};
    for ( usize i = 0; i < count; ++i ) {
      volatile F x = values[(offset + i) % 8];
      input.lane[i] = x;
    }
    const V x = s::__wasm_pack<V>(input);
    const V roots[] = { m::mk::sqrt(x), m::mk::pow_ns::sqrt(x), m::vsqrt(x), s::sqrt(x), s::svml_sqrt(x), s::sqrt_round(x, 0) };
    const V inverse[] = { s::invsqrt(x), s::rsqrt14(x), m::vrsqrt_approx(x) };
    const auto masked = s::__wasm_unpack<F>(s::mask_sqrt(x, 0xaaaa, x));
    const auto masked_zero = s::__wasm_unpack<F>(s::maskz_sqrt(0xaaaa, x));
    const auto reciprocal = s::__wasm_unpack<F>(m::mk::rsqrt(x));
    for ( usize i = 0; i < count; ++i ) {
      const auto j = (offset + i) % 8;
      const F root = expected[j];
      const auto equal = [](F a, F b) { return w::isnan(b) ? w::isnan(a) : w::bits(a) == w::bits(b); };
      for ( auto y : roots )
        if ( !equal(s::__wasm_unpack<F>(y).lane[i], root) ) return false;
      for ( auto z : inverse )
        if ( !equal(s::__wasm_unpack<F>(z).lane[i], F(1) / root) ) return false;
      if ( !equal(masked.lane[i], i & 1 ? root : input.lane[i]) ) return false;
      if ( !equal(masked_zero.lane[i], i & 1 ? root : F(0)) ) return false;
      if ( !equal(reciprocal.lane[i], root == F(0) ? inf : F(1) / root) ) return false;
    }
  }
  return true;
}

int
main()
{
  volatile long double large = 0x1p12000L;
  volatile long double tiny = w::from<long double>(1);
  if ( m::sqrt(large) != 0x1p6000L || m::mk::pow_ns::sqrt(tiny) != 0x1p-8247L || m::frsqrt(large) != 0x1p-6000L ) return 6;
  volatile float a = -0.0f;
  volatile double b = 0x1p-1074;
  if ( w::bits(root32(a)) != 0x80000000u || w::bits(m::ss_sqrt(a)) != 0x80000000u || !w::isinf(m::ss_rsqrt(a)) ) return 6;
  if ( m::fsqrt_simd(a) != 0 || m::frsqrt(a) != w::from<float>(w::format<float>::infinity) ) return 6;
  if ( root64(b) != 0x1p-537 || m::sd_sqrt(b) != 0x1p-537 || m::sd_rsqrt(b) != 0x1p537 ) return 6;
  if ( !packet<s::f128>() || !packet<s::d128>() || !packet<s::f256>() || !packet<s::d256>() || !packet<s::f512>() || !packet<s::d512>() )
    return 6;
  return 1;
}
