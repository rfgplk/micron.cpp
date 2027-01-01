//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/mk.hpp"
#include "../snowball/snowball.hpp"

namespace
{
namespace math = micron::math;
namespace ieee = math::ieee;

static_assert(math::nth_root(-32.0, 5) == -2);
static_assert(math::mk::pow_ns::nth_root(81.0f, -4) == 0x1.555556p-2f);
static_assert(ieee::is_nan(math::nth_root(1.0, 0)));
static_assert(ieee::is_nan(math::nth_root(-4.0, -2)));

template<typename F>
bool
specials()
{
  using T = ieee::traits<F>;
  const auto negative = T::sign_mask;
  const F p = ieee::inf_v<F>(0), m = ieee::inf_v<F>(1);
  // load the two zeros independently when fast math treats their signs as interchangeable
  volatile typename T::uint_type pos_zero = 0, neg_zero = negative;
  const F zero_input = ieee::from_bits<F>(pos_zero), z = ieee::from_bits<F>(neg_zero);
  const F nan = ieee::qnan_v<F>();
  const i64 degrees[] = { -0x7fffffffffffffffLL - 1, -33, -10, -5, -4, -3, -2, -1, 1, 2, 3, 4, 5, 6, 9, 0x7fffffffffffffffLL };
  for ( i64 n : degrees ) {
    const auto sign = (n & 1) ? negative : 0;
    const auto zero = n < 0 ? T::exp_mask : 0;
    const auto inf = n < 0 ? 0 : T::exp_mask;
    if ( ieee::to_bits(math::nth_root(zero_input, n)) != zero || ieee::to_bits(math::nth_root(z, n)) != (zero | sign) ) return false;
    if ( ieee::to_bits(math::nth_root(p, n)) != inf || !ieee::is_nan(math::nth_root(nan, n)) ) return false;
    if ( n & 1 ) {
      if ( ieee::to_bits(math::nth_root(m, n)) != (inf | sign) || math::nth_root(F(-1), n) != -1 ) return false;
    } else if ( !ieee::is_nan(math::nth_root(m, n)) || !ieee::is_nan(math::nth_root(F(-1), n)) ) {
      return false;
    }
  }
  return math::nth_root(F(8), degrees[0]) == 1 && math::nth_root(F(-8), degrees[sizeof(degrees) / sizeof(i64) - 1]) == -1;
}

bool
references()
{
  struct reference {
    f64 x;
    i64 n;
    f64 expected;
  };

  // rounded to nearest using mpfr rootn at 192 bits
  constexpr reference cases[] = {
    { 0x0.0000000000001p-1022, 5, 0x1.2611186bae675p-215 },
    { 0x1p-1022, -7, 0x1p+146 },
    { 0x1.fffffffffffffp+1023, 7, 0x1.381147622f886p+146 },
    { 0x1.fffffffffffffp+1023, -4, 0x1p-256 },
    { 0x1.fffffffffffffp-1, 11, 0x1p+0 },
    { 0x1.32d1fb35467c1p-1007, -11, 0x1.6f86ca4054073p+91 },
    { -0x1.f13159e142dd4p+963, -13, -0x1.cd40744d234adp-75 },
    { -0x0.012321p-1022, 5, -0x1.06ab4c3287b4p-206 },
    { 0x1p-149, 5, 0x1.2611186bae675p-30 },
    { 0x1.fffffep+127, -11, 0x1.4962df07ce4eap-12 },
    { 0x1p+1, 19, 0x1.0982fe34c71f4p+0 },
    { -0x1.8p+1, 7, -0x1.2b8095f3619a4p+0 },
    { 0x1p+5, 5, 0x1p+1 },
  };
  for ( auto [x, n, expected] : cases ) {
    const auto a = ieee::to_bits(math::nth_root(x, n));
    const auto b = ieee::to_bits(expected);
    if ( a - b + 1 > 2 ) return false;
    if ( x >= 0x1p-126 && x <= 0x1.fffffep+127 && f64(f32(x)) == x ) {
      const auto c = ieee::to_bits(math::nth_root(f32(x), n));
      const auto d = ieee::to_bits(f32(expected));
      if ( c - d + 1 > 2 ) return false;
    }
  }
  return true;
}

template<typename F>
bool
round_trip()
{
  u64 state = 0x94d049bb133111ebULL;
  for ( i32 i = 0; i < 16384; ++i ) {
    state = state * 0x5851f42d4c957f2dULL + 1;
    const i32 degree = 2 + i % 31;
    const bool reciprocal = state & 1;
    F x = F(0.125 + f64(state >> 11) * 0x1.f8p-51);
    if ( (degree & 1) && (state & 2) ) x = -x;
    const F root = math::nth_root(x, reciprocal ? -degree : degree);
    f64 power = 1;
    for ( i32 j = 0; j < degree; ++j ) power *= root;
    const f64 scale = reciprocal ? power * x : power / x;
    const f64 tolerance = degree * (sizeof(F) == 4 ? 0x1p-22 : 0x1p-51);
    if ( !(scale >= 1 - tolerance && scale <= 1 + tolerance) ) return false;
  }
  return true;
}

#if defined(__micron_math_packed) && (defined(__micron_arch_wasm_any) || !defined(__micron_simd_generic))
template<typename V>
bool
packets()
{
  using F = math::mk::elem_t<V>;
  using T = ieee::traits<F>;
  using U = typename T::uint_type;
  constexpr usize width = math::mk::lanes_v<V>;
  const U special[] = { 0,
                        T::sign_mask,
                        1,
                        T::sign_mask | 1,
                        T::mant_mask,
                        T::exp_mask,
                        T::exp_mask | T::sign_mask,
                        T::exp_mask | 1,
                        T::exp_mask - 1,
                        T::implicit_one };
  const i64 degrees[] = { 0, 1, 2, 3, 4, 5, 6, 7, 11, 128, -1, -2, -3, -4, -5, -63, -0x7fffffffffffffffLL - 1, 0x7fffffffffffffffLL };
  u64 state = 0xffc7ea216b2cf065ULL;
  for ( auto n : degrees ) {
    for ( usize offset = 0; offset < 4096; offset += width ) {
      U in[width];
      F out[width];
      for ( usize i = 0; i < width; ++i ) {
        state = state * 0x5851f42d4c957f2dULL + 1;
        const auto j = offset + i;
        in[i] = j % 3 == 0 && j / 3 < sizeof(special) / sizeof(U) ? special[j / 3] : U(state);
      }
      const V y = math::nth_root(__builtin_bit_cast(V, in), n);
      __builtin_memcpy(out, &y, sizeof(y));
      for ( usize i = 0; i < width; ++i ) {
        const F a = math::nth_root(ieee::from_bits<F>(in[i]), n);
        const auto b = ieee::to_bits(out[i]);
        if ( ieee::is_nan(a) ) {
          if ( !ieee::is_nan(out[i]) ) return false;
        } else if ( !ieee::is_finite(a) || a == F(0) ) {
          if ( b != ieee::to_bits(a) ) return false;
        } else if ( b - ieee::to_bits(a) + 2 > 4 ) {
          return false;
        }
      }
    }
  }
  return true;
}
#endif
}      // namespace

int
main()
{
  sb::test_case("nth root signed zeros and domains");
  sb::require_true(specials<f32>());
  sb::require_true(specials<f64>());
  sb::end_test_case();
  sb::test_case("nth root rounded references and integer power round trips");
  sb::require_true(references());
  volatile u32 smallest = 1, tiny32 = 0x791151u, large32 = 0x7f21d28eu;
  sb::require_true(ieee::to_bits(math::nth_root(ieee::from_bits<f32>(smallest), 5)) == 0x3093088cu);
  volatile u64 tiny64 = 0x97a3c4d93f902ULL;
  sb::require_true(ieee::to_bits(math::nth_root(ieee::from_bits<f32>(tiny32), -1)) == 0x7e87544du);
  sb::require_true(ieee::to_bits(math::nth_root(ieee::from_bits<f64>(tiny64), -1)) == 0x7fdb02ea97b160e0ULL);
  sb::require_true(ieee::to_bits(math::nth_root(ieee::from_bits<f32>(large32), -1)) == 0x329f95u);
  sb::require_true(ieee::to_bits(math::nth_root(0x1.8p-127f, -1)) == ieee::to_bits(0x1.555556p126f));
  sb::require_true(ieee::to_bits(math::nth_root(0x1p127f, -1)) == ieee::to_bits(0x1p-127f));
  sb::require_true(ieee::to_bits(math::nth_root(0x1.8p-1023, -1)) == ieee::to_bits(0x1.5555555555555p1022));
  sb::require_true(ieee::to_bits(math::nth_root(0x1p1023, -1)) == ieee::to_bits(0x1p-1023));
  sb::require_true(round_trip<f32>());
  sb::require_true(round_trip<f64>());
  sb::end_test_case();
#if defined(__micron_math_packed) && (defined(__micron_arch_wasm_any) || !defined(__micron_simd_generic))
  sb::test_case("packet nth roots with mixed exponents and exceptional lanes");
  sb::require_true(packets<micron::simd::f128>());
#if !defined(__micron_arch_arm32)
  sb::require_true(packets<micron::simd::d128>());
#endif
#if defined(__micron_x86_avx2) || defined(__micron_arch_wasm_any)
  sb::require_true(packets<micron::simd::f256>());
  sb::require_true(packets<micron::simd::d256>());
#endif
#if defined(__micron_x86_avx512f) || defined(__micron_arch_wasm_any)
  sb::require_true(packets<micron::simd::f512>());
  sb::require_true(packets<micron::simd::d512>());
#endif
  sb::end_test_case();
#endif
  return 1;
}
