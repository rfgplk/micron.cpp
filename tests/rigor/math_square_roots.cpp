//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/mk.hpp"
#include "../../src/math/trig.hpp"
#include "../snowball/snowball.hpp"

namespace m = micron::math;
namespace ieee = m::ieee;
namespace simd = micron::simd;

static_assert(m::mk::pow_ns::sqrt(2.0) == 0x1.6a09e667f3bcdp0);
static_assert(m::mk::pow_ns::sqrt(0x1p-149f) == 0x1.6a09e6p-75f);
static_assert(m::mk::pow_ns::rsqrt(4.0, m::policy::fast) == 0.5);
static_assert(ieee::to_bits(m::fsqrt(-0.0)) == 0x8000000000000000ULL);
static_assert(ieee::is_nan(m::fsqrt(-1.0f)));
static_assert(ieee::is_nan(m::frsqrt(-1.0)));
static_assert(m::fsqrt(u64(0)) == 0 && m::fsqrt(u64(1)) == 1 && m::fsqrt(u64(2)) == 1);
static_assert(m::fsqrt(~u64(0)) == 0xffffffffu);
static_assert(m::fsqrt(i64(0x3fffffffffffffff)) == 0x7fffffff);
static_assert(m::fsqrt(i32(-1)) == 0);
static_assert(m::fsqrt(i64(-1)) == 0);
static_assert(m::fsqrt(~u32(0)) == 65535);

static u64
sample() noexcept
{
  static u64 state = 0x53c001cad04d10b5ULL;
  state ^= state << 13;
  state ^= state >> 7;
  state ^= state << 17;
  return state;
}

// take one bit of the result for each pair of input bits
template<typename F>
static F
oracle(F x)
{
  using T = ieee::traits<F>;
  using U = typename T::uint_type;
  const U bits = ieee::to_bits(x);
  if ( !bits ) return x;
  int e = int(bits >> T::mant_bits) - T::exp_bias;
  U mantissa = bits & T::mant_mask;
  if ( bits < T::implicit_one ) {
    ++e;
    while ( mantissa < T::implicit_one ) {
      mantissa <<= 1;
      --e;
    }
  } else {
    mantissa |= T::implicit_one;
  }
  if ( e & 1 ) {
    mantissa <<= 1;
    --e;
  }

  U root = 0, rem = 0;
  for ( int i = T::mant_bits; i >= 0; --i ) {
    const int shift = 2 * i - T::mant_bits;
    const U digit = (shift >= 0 ? mantissa >> shift : mantissa << -shift) & 3;
    rem = (rem << 2) | digit;
    root <<= 1;
    const U trial = 2 * root + 1;
    if ( rem >= trial ) {
      rem -= trial;
      ++root;
    }
  }
  // the midpoint squared exceeds the lower square by the root plus one quarter
  return ieee::from_bits<F>((U(e / 2 + T::exp_bias - 1) << T::mant_bits) + root + U(rem > root));
}

template<typename F>
static bool
scalar()
{
  using T = ieee::traits<F>;
  using U = typename T::uint_type;
  const U cases[] = { U(0),
                      T::sign_mask,
                      T::exp_mask,
                      T::exp_mask | T::sign_mask,
                      T::exp_mask | T::quiet_nan_bit | U(17),
                      T::sign_mask | T::implicit_one,
                      T::sign_mask | U(1) };
  for ( U b : cases ) {
    volatile U input = b;
    const F x = ieee::from_bits<F>(input);
    const F y = m::sqrt(x), z = m::frsqrt(x), fast = m::mk::pow_ns::rsqrt(x, m::policy::fast);
    if ( (b << 1) == 0 ) {
      if ( ieee::to_bits(y) != b || ieee::to_bits(z) != T::exp_mask || ieee::to_bits(fast) != T::exp_mask ) return false;
    } else if ( b == T::exp_mask ) {
      if ( ieee::to_bits(y) != b || ieee::to_bits(z) != 0 || ieee::to_bits(fast) != 0 ) return false;
    } else if ( !ieee::is_nan(y) || !ieee::is_nan(z) || !ieee::is_nan(fast) ) {
      return false;
    }
  }
  for ( U exponent = 0; exponent < T::exp_mask; exponent += T::implicit_one ) {
    for ( int i = 0; i < 32; ++i ) {
      const U mantissa = i == 0 ? 0 : i == 1 ? T::mant_mask : i == 2 ? 1 : U(sample()) & T::mant_mask;
      if ( !exponent && !mantissa ) continue;
      const F x = ieee::from_bits<F>(exponent | mantissa);
      const F y = oracle(x);
      volatile F denominator = y;
      const F ref = F(1) / denominator;
      if ( ieee::to_bits(m::fsqrt(x)) != ieee::to_bits(y) ) return false;
      if ( ieee::to_bits(m::frsqrt(x)) != ieee::to_bits(ref) ) return false;
      const F fast = m::mk::pow_ns::rsqrt(x, m::policy::fast);
      if ( ieee::is_nan(fast) || ieee::ulp_distance(fast, ref) > 4 ) return false;
    }
  }
  return true;
}

static bool
integers()
{
  volatile u64 square = 0x4000000100000001ULL;
  if ( m::fsqrt(u64(square)) != 0x80000001u || m::fsqrt(i64(square)) != 0x80000001u ) return false;
  for ( int i = 0; i < 65536; ++i ) {
    const u64 q = i ? u32(sample()) : 0xffffffffu;
    const u64 x = q * q;
    if ( m::fsqrt(x) != q || (x && m::fsqrt(x - 1) != q - 1) || (x && m::fsqrt(x + 1) != q) ) return false;
    if ( x && x < (u64(1) << 63) && u64(m::fsqrt(i64(x - 1))) != q - 1 ) return false;
  }
  return true;
}

#if ( defined(__micron_x86_sse2) || defined(__micron_arm_neon) ) && !defined(__micron_simd_generic)
template<typename V>
static bool
packed()
{
  using F = m::mk::elem_t<V>;
  using T = ieee::traits<F>;
  using U = typename T::uint_type;

  struct packet {
    F lane[m::mk::lanes_v<V>];
  };

  const U edge[] = { 0,
                     T::sign_mask,
                     T::exp_mask,
                     T::exp_mask | T::quiet_nan_bit,
                     T::sign_mask | T::implicit_one,
                     T::implicit_one,
                     T::exp_mask - 1,
                     T::implicit_one + 1,
                     U(1),
                     T::sign_mask | U(1),
                     T::mant_mask };
  for ( usize i = 0; i < 4096; ++i ) {
    packet in{};
    for ( auto &v : in.lane ) {
      U b = U(sample()) & ~T::sign_mask;
      if ( b < T::implicit_one || b >= T::exp_mask ) b = T::implicit_one;
      v = ieee::from_bits<F>(b);
    }
    if ( i < sizeof(edge) / sizeof(U) ) in.lane[i % m::mk::lanes_v<V>] = ieee::from_bits<F>(edge[i]);
    const V x = __builtin_bit_cast(V, in);
    const auto roots = __builtin_bit_cast(packet, m::mk::sqrt(x));
    const auto direct = __builtin_bit_cast(packet, m::vsqrt(x));
    const auto inverse = __builtin_bit_cast(packet, m::mk::rsqrt(x));
    for ( usize j = 0; j < m::mk::lanes_v<V>; ++j ) {
      const U b = ieee::__classification_bits(in.lane[j]);
      const F y = roots.lane[j], z = inverse.lane[j];
      const F raw = direct.lane[j];
      if ( (b << 1) == 0 ) {
        if ( ieee::__classification_bits(y) != b || ieee::__classification_bits(raw) != b || ieee::__classification_bits(z) != T::exp_mask )
          return false;
      } else if ( b == T::exp_mask ) {
        if ( ieee::__classification_bits(y) != b || ieee::__classification_bits(raw) != b || ieee::__classification_bits(z) != 0 )
          return false;
      } else if ( b > T::exp_mask ) {
        if ( !ieee::is_nan(y) || !ieee::is_nan(z) || !ieee::is_nan(raw) ) return false;
      } else {
        const F want = oracle(in.lane[j]);
        if ( ieee::is_nan(y) || ieee::is_nan(z) || ieee::__classification_bits(raw) != ieee::to_bits(want) ) return false;
#if defined(__micron_arch_arm32)
        if ( ieee::ulp_distance(y, want) > 4 ) return false;
#else
        if ( y != want ) return false;
#endif
        if ( ieee::ulp_distance(z, F(1) / want) > 4 ) return false;
      }
    }
  }
  return true;
}
#endif

int
main()
{
  sb::test_case("scalar square roots across every exponent");
  sb::require_true(scalar<float>());
  sb::require_true(scalar<double>());
  sb::end_test_case();

  sb::test_case("integer roots straddling perfect squares");
  sb::require_true(integers());
  sb::end_test_case();

#if ( defined(__micron_x86_sse2) || defined(__micron_arm_neon) ) && !defined(__micron_simd_generic)
  sb::test_case("packed roots with mixed lanes");
  sb::require_true(packed<simd::f128>());
#if !defined(__micron_arch_arm32)
  sb::require_true(packed<simd::d128>());
#endif
#if defined(__micron_x86_avx2)
  sb::require_true(packed<simd::f256>());
  sb::require_true(packed<simd::d256>());
#endif
#if defined(__micron_x86_avx512f)
  sb::require_true(packed<simd::f512>());
  sb::require_true(packed<simd::d512>());
#endif
  sb::end_test_case();
#endif
  return 1;
}
