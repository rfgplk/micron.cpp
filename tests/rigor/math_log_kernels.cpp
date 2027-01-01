//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/log.hpp"
#include "../../src/math/mk.hpp"
#include "../../src/std.hpp"
#include "../snowball/snowball.hpp"

namespace
{
namespace math = micron::math;
namespace scalar = math::mkbits::log_ns;
namespace ieee = math::ieee;
namespace simd = micron::simd;

static_assert(math::log2(2.0) == 1.0);
static_assert(math::log1p(0.0) == 0.0);
static_assert(math::mk::log_ns::log(1.0) == 0.0);
static_assert(math::mk::log_ns::log10(1.0f) == 0.0f);
static_assert(scalar::log2(0x1p-1074) == -1074);
static_assert(scalar::log2(0x1p-149f) == -149);
static_assert(scalar::log1p(1.0) == 0x1.62e42fefa39efp-1);
static_assert(scalar::log1p(-0x1p-80) == -0x1p-80);
static_assert(math::cr::log(1.0) == 0.0);
static_assert(math::cr::log(0x1.6400000000001p-1) == -0x1.741d876c67bafp-2);
#if defined(__micron_arch_wasm_any)
static_assert(math::log(0x1p1200L) > 831 && math::log(0x1p1200L) < 832);
static_assert(math::flog10(0x1p-1200L) < -361 && math::flog10(0x1p-1200L) > -362);
static_assert(math::log(1.0L + 0x1p-80L) > 0);
#endif

template<typename F>
bool
within(F actual, F expected, u32 ulps)
{
  const auto a = ieee::__classification_bits(actual);
  const auto b = ieee::__classification_bits(expected);
  if ( ieee::is_nan(expected) ) return ieee::is_nan(actual);
  if ( ieee::is_inf(expected) || (b << 1) == 0 ) return a == b;
  return (a < b ? b - a : a - b) <= ulps;
}

bool
references()
{
  // independent values rounded from ninety decimal digits at the scalar and vector reduction boundaries
  struct sample {
    f64 x, ln, binary, decimal, plus;
  };

  constexpr sample cases[]
      = { { 0x1.64p-1, -0x1.741d876c67bb1p-2, -0x1.0c6caaf0c5597p-1, -0x1.43371cde076c2p-3, 0x1.0e44985d1cc8cp-1 },
          { 0x1.6400000000001p-1, -0x1.741d876c67bafp-2, -0x1.0c6caaf0c5595p-1, -0x1.43371cde076bfp-3, 0x1.0e44985d1cc8dp-1 },
          { 0x1.5ffffffffffffp-1, -0x1.7fafa3bd8151fp-2, -0x1.14c560fe68afbp-1, -0x1.4d43f8275a486p-3, 0x1.0be72e4252a82p-1 },
          { 0x1.5555555555555p-1, -0x1.9f323ecbf984dp-2, -0x1.2b803473f7ad2p-1, -0x1.68a288b60b7fdp-3, 0x1.058aefa811451p-1 },
          { 0x1.5555555555555p+0, 0x1.269621134db91p-2, 0x1.a8ff971810a5dp-2, 0x1.ffbfc2bbc7802p-4, 0x1.b1d10670aae99p-1 },
          { 0x1.0000000000001p+0, 0x1.fffffffffffffp-53, 0x1.71547652b82fdp-52, 0x1.bcb7b1526e50dp-54, 0x1.62e42fefa39f0p-1 },
          { 0x1.fffffffffffffp-1, -0x1p-53, -0x1.71547652b82fep-53, -0x1.bcb7b1526e50fp-55, 0x1.62e42fefa39efp-1 },
          { 0x1p-53, -0x1.25e4f7b2737fap+5, -53, -0x1.fe8bffd88220ep+3, 0x1p-53 },
          { 0x1p-1074, -0x1.74385446d71c3p+9, -1074, -0x1.434e6420f4374p+8, 0x1p-1074 },
          { 0x1p-1022, -0x1.6232bdd7abcd2p+9, -1022, -0x1.33a7146f72a42p+8, 0x1p-1022 },
          { 0x1.1a5dbp+54, 0x1.2c394a95a353cp+5, 0x1.b121a21194418p+5, 0x1.04c565221043fp+4, 0x1.2c394a95a353cp+5 },
          { 0x1.fffffffffffffp+1023, 0x1.62e42fefa39efp+9, 1024, 0x1.34413509f79ffp+8, 0x1.62e42fefa39efp+9 } };
  for ( auto row : cases ) {
    if ( !within(math::cr::log(row.x), row.ln, 0) || !within(scalar::log(row.x), row.ln, 1) || !within(scalar::log2(row.x), row.binary, 1)
         || !within(scalar::log10(row.x), row.decimal, 2) || !within(scalar::log1p(row.x), row.plus, 1) )
      return false;
  }
  // adjacent rounding boundaries near unity cross the error interval of the split approximation
  volatile f64 above = 0x1.0141473d55615p+0, below = 0x1.01b14509aaa9cp+0;
  if ( math::cr::log(f64(above)) != 0x1.407e4b85718fp-8 || math::cr::log(f64(below)) != 0x1.afd80001f89cep-8 ) return false;
  // these single precision logarithms lie close to rounding midpoints
  constexpr u32 midpoint[][2]
      = { { 0x3f2f24efu, 0xbec256a9u }, { 0x3f80f6cdu, 0x3bf5e041u }, { 0x3f81ffffu, 0x3c7e04c7u }, { 0x3f44fcf4u, 0xbe862956u } };
  for ( const auto &pair : midpoint ) {
    const auto x = ieee::from_bits<f32>(pair[0]);
    if ( ieee::to_bits(scalar::log(x)) != pair[1] || ieee::to_bits(math::cr::log(x)) != pair[1] ) return false;
  }
  return within(math::cr::log(ieee::from_bits<f32>(1)), f32(-0x1.9d1dap+6f), 0)
         && ieee::is_nan(math::cr::log(ieee::from_bits<f32>(0x80000001u)));
}

#if defined(__micron_math_packed) && (defined(__micron_arch_wasm_any) || !defined(__micron_simd_generic))
template<typename F, typename V>
bool
sweep()
{
  using T = ieee::traits<F>;
  using U = typename T::uint_type;
  constexpr usize width = sizeof(V) / sizeof(F);
  constexpr U one = ieee::to_bits(F(1));
  constexpr U edges[] = { 0,
                          T::sign_mask,
                          T::exp_mask,
                          T::exp_mask | T::sign_mask,
                          T::exp_mask | T::quiet_nan_bit | 73,
                          T::sign_mask | T::exp_mask | T::quiet_nan_bit | 5,
                          1,
                          T::sign_mask | 1,
                          T::mant_mask,
                          T::implicit_one,
                          T::exp_mask - 1,
                          one,
                          one - 1,
                          one + 1,
                          T::sign_mask | one,
                          T::sign_mask | (one - 1),
                          T::sign_mask | (one + 1) };
  u64 state = 0x4abfc90623107d5dULL;
  for ( usize n = 0; n < 65536; n += width ) {
    U input[width];
    F natural[width], binary[width], decimal[width], plus[width];
    for ( usize j = 0; j < width; ++j ) {
      state ^= state << 13;
      state ^= state >> 7;
      state ^= state << 17;
      const auto i = n + j;
      input[j] = U(state) & ~T::sign_mask;
      if ( i % 4 == 1 ) input[j] = (U(state) & T::mant_mask) | one;
      if ( i % 4 == 2 ) input[j] = (U(state) & T::mant_mask) | ieee::to_bits(F(i & 64 ? -0.5 : 0.5));
      if ( i % 4 == 3 ) input[j] = U((i >> 2) % (2 * T::exp_bias + 1)) << T::mant_bits;
      if ( i % 3 == 0 && i / 3 < sizeof(edges) / sizeof(U) ) input[j] = edges[i / 3];
    }
    const auto x = math::bits::bit_cast<V>(input);
    const auto y = math::mk::log_ns::log(x);
    const auto z = math::mk::log_ns::log2(x);
    const auto w = math::mk::log_ns::log10(x);
    const auto p = math::mk::log_ns::log1p(x);
    __builtin_memcpy(natural, &y, sizeof(V));
    __builtin_memcpy(binary, &z, sizeof(V));
    __builtin_memcpy(decimal, &w, sizeof(V));
    __builtin_memcpy(plus, &p, sizeof(V));
    for ( usize j = 0; j < width; ++j ) {
      const auto v = ieee::from_bits<F>(input[j]);
      if ( !within(natural[j], scalar::log(v), 2) || !within(binary[j], scalar::log2(v), 3) || !within(decimal[j], scalar::log10(v), 3)
           || !within(plus[j], scalar::log1p(v), 3) )
        return false;
      if ( input[j] && input[j] < T::exp_mask && !(input[j] & T::mant_mask) && binary[j] != F(int(input[j] >> T::mant_bits) - T::exp_bias) )
        return false;
    }
  }
  return true;
}
#endif
}      // namespace

int
main()
{
  sb::test_case("scalar logarithm precision across bin boundaries and extreme exponents");
  sb::require_true(references());
  sb::end_test_case();
#if defined(__micron_math_packed) && (defined(__micron_arch_wasm_any) || !defined(__micron_simd_generic))
  sb::test_case("packed logarithms preserve mixed ordinary and exceptional lanes");
  sb::require_true(sweep<f32, simd::f128>());
#if !defined(__micron_arch_arm32)
  sb::require_true(sweep<f64, simd::d128>());
#endif
#if defined(__micron_x86_avx2)
  sb::require_true(sweep<f32, simd::f256>());
  sb::require_true(sweep<f64, simd::d256>());
#endif
#if defined(__micron_x86_avx512f)
  sb::require_true(sweep<f32, simd::f512>());
  sb::require_true(sweep<f64, simd::d512>());
#endif
  sb::end_test_case();
#endif
  return 1;
}
