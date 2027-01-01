//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/mk.hpp"
#include "../../src/std.hpp"
#include "../snowball/snowball.hpp"

namespace
{
namespace math = micron::math;
namespace ieee = math::ieee;
namespace simd = micron::simd;

static_assert(math::cbrt(f32(-8)) == f32(-2));
static_assert(math::cbrt(f32(343)) == f32(7));
static_assert(math::cbrtd(f64(-27)) == f64(-3));
static_assert(math::cbrtd(f64(1000)) == f64(10));
static_assert(math::cbrtdl(flong(-64)) == flong(-4));
static_assert(math::mk::pow_ns::cbrt(0x1p-1074) == 0x1p-358);
#if !defined(__micron_no_long_double) && __micron_ldbl_max_exp > 1024
static_assert(math::cbrtdl(-0x1p1536L) == -0x1p512L);
static_assert(math::cbrtdl(0x1p-1536L) == 0x1p-512L);
#endif

template<typename F>
bool
brackets(typename ieee::traits<F>::uint_type x, F root)
{
  using T = ieee::traits<F>;
  const auto raw = ieee::to_bits(root);
  const auto a = x & ~T::sign_mask;
  if ( !a || a == T::exp_mask ) return raw == x;
  // an x87 register load quiets a signalling nan
  if ( a > T::exp_mask ) return raw == x || raw == (x | T::quiet_nan_bit);
  if ( (raw ^ x) & T::sign_mask ) return false;
  const auto r = raw & ~T::sign_mask;
  if ( r < T::implicit_one || r >= T::exp_mask ) return false;

  // remove three times the root exponent before cubing its two nearest neighbours on either side
  const int e = int(r >> T::mant_bits) - T::exp_bias;
  const int k = a < T::implicit_one ? 1 - T::exp_bias - T::mant_bits : int(a >> T::mant_bits) - T::exp_bias;
  if ( k - 3 * e < -T::mant_bits - 1 || k - 3 * e > 3 ) return false;
  const f64 m = a < T::implicit_one ? f64(a) : f64(ieee::pack<F>(0, 0, a & T::mant_mask));
  const f64 target = m * ieee::pack<f64>(0, k - 3 * e, 0);
  const auto center = ieee::to_bits(ieee::pack<F>(0, 0, r & T::mant_mask));
  const f64 lo = f64(ieee::from_bits<F>(center - 2));
  const f64 hi = f64(ieee::from_bits<F>(center + 2));
  return lo * lo * lo <= target && target <= hi * hi * hi;
}

template<typename F, typename V, typename Fn>
bool
sweep(Fn fn)
{
  using T = ieee::traits<F>;
  using U = typename T::uint_type;
  constexpr usize width = sizeof(V) / sizeof(F);
  constexpr U edge[] = { 0,
                         T::sign_mask,
                         T::exp_mask,
                         T::exp_mask | T::sign_mask,
                         T::exp_mask | T::quiet_nan_bit | 37,
                         T::exp_mask | T::sign_mask | T::quiet_nan_bit | 23,
                         1,
                         T::sign_mask | 1,
                         T::mant_mask,
                         T::implicit_one,
                         T::implicit_one + 1,
                         T::exp_mask - 1,
                         T::sign_mask | (T::exp_mask - 1) };
  u64 state = 0x3c9ead4507bf6291ULL;
  for ( usize n = 0; n < (usize(1) << (T::exp_bits + 6)); n += width ) {
    U input[width];
    F output[width];
    for ( usize lane = 0; lane < width; ++lane ) {
      state ^= state << 13;
      state ^= state >> 7;
      state ^= state << 17;
      const usize i = n + lane;
      U mant = U(state) & T::mant_mask;
      if ( !(i % 16) ) mant = 0;
      if ( i % 16 == 1 ) mant = T::mant_mask;
      input[lane] = (U(i >> 6) << T::mant_bits) | mant | (i & 1 ? T::sign_mask : 0);
      if ( i % 3 == 0 && i / 3 < sizeof(edge) / sizeof(U) ) input[lane] = edge[i / 3];
    }
    const V answer = fn(math::bits::bit_cast<V>(input));
    __builtin_memcpy(output, &answer, sizeof(V));
    for ( usize lane = 0; lane < width; ++lane )
      if ( !brackets<F>(input[lane], output[lane]) ) return false;
  }
  return true;
}
}      // namespace

int
main()
{
  sb::test_case("scalar cube roots across every exponent");
  sb::require_true(sweep<f32, f32>([](f32 x) { return math::cbrt(x); }));
  sb::require_true(sweep<f64, f64>([](f64 x) { return math::cbrtd(x); }));
  sb::end_test_case();

#if defined(__micron_arch_wasm_any) || (!defined(__micron_simd_generic) && (defined(__micron_x86_sse2) || defined(__micron_arm_neon)))
  sb::test_case("packed cube roots with mixed signs and exceptional lanes");
#if defined(__micron_math_packed)
  const auto packed = [](auto x) { return math::cbrt(x); };
#else
  const auto packed = [](auto x) { return math::mk::cbrt(x); };
#endif
  sb::require_true(sweep<f32, simd::f128>(packed));
#if !defined(__micron_arch_arm32)
  sb::require_true(sweep<f64, simd::d128>(packed));
#endif
#if defined(__micron_x86_avx2) || defined(__micron_arch_wasm_any)
  sb::require_true(sweep<f32, simd::f256>(packed));
  sb::require_true(sweep<f64, simd::d256>(packed));
#endif
#if defined(__micron_x86_avx512f) || defined(__micron_arch_wasm_any)
  sb::require_true(sweep<f32, simd::f512>(packed));
  sb::require_true(sweep<f64, simd::d512>(packed));
#endif
  sb::end_test_case();
#endif
  return 1;
}
