// Copyright (c) 2026- David Lucius Severus
// Distributed under the Boost Software License, Version 1.0.
// See accompanying file LICENSE_1_0.txt or http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../../../math/bits/trig.hpp"
#include "../simd/math.hpp"
#include "packed_types.hpp"

namespace micron::math::mk
{
#define __MC_WASM_PACKED(NAME, NS)                                                                                                         \
  template<packed_real V> inline V NAME(V x) noexcept                                                                                      \
  {                                                                                                                                        \
    return simd::__wasm_math_map<elem_t<V>>(x, [](elem_t<V> a) { return mkbits::NS::NAME<elem_t<V>>(a); });                                \
  }
__MC_WASM_PACKED(sqrt, sqrt_ns)
__MC_WASM_PACKED(rsqrt, sqrt_ns)
__MC_WASM_PACKED(fabs, manip)
__MC_WASM_PACKED(fneg, manip)
__MC_WASM_PACKED(ceil, round_ns)
__MC_WASM_PACKED(floor, round_ns)
__MC_WASM_PACKED(trunc, round_ns)
__MC_WASM_PACKED(rint, round_ns)
#undef __MC_WASM_PACKED

#define __MC_WASM_NUMERIC(NAME)                                                                                                            \
  template<packed_real V> inline V NAME(V x) noexcept { return simd::NAME(x); }
__MC_WASM_NUMERIC(exp)
__MC_WASM_NUMERIC(exp2)
__MC_WASM_NUMERIC(exp10)
__MC_WASM_NUMERIC(expm1)
__MC_WASM_NUMERIC(log)
__MC_WASM_NUMERIC(log2)
__MC_WASM_NUMERIC(log10)
__MC_WASM_NUMERIC(log1p)
#undef __MC_WASM_NUMERIC

template<packed_real V>
inline V
copysign(V a, V b) noexcept
{
  return simd::__wasm_math_zip<elem_t<V>>(a, b, [](elem_t<V> x, elem_t<V> y) { return mkbits::manip::copysign(x, y); });
}

#if defined(__micron_wasm_simd128)
template<packed_real V> struct __sincos_result {
  V s, c;
};

template<packed_real V, typename Mask>
[[gnu::noinline, gnu::cold]] inline __sincos_result<V>
__sincos_large(V x, Mask valid, V s, V c) noexcept
{
  using F = elem_t<V>;
  for ( usize i = 0; i < lanes_v<V>; ++i ) {
    if ( valid[i] ) continue;
    F si, ci;
    mkbits::trig_ns::sincos<F>(x[i], si, ci);
    s[i] = si;
    c[i] = ci;
  }
  return { s, c };
}
#endif

template<packed_real V>
[[gnu::always_inline]] inline void
sincos(V x, V *s, V *c) noexcept
{
  using F = elem_t<V>;
#if defined(__micron_wasm_simd128)
  if constexpr ( sizeof(V) > 16 ) {
    for ( usize i = 0; i < sizeof(V) / 16; ++i ) mk::sincos(x.block[i], &s->block[i], &c->block[i]);
  } else {
    using K = wasm::math::__kernel<V>;
    using I = typename K::I;
    using U = typename K::U;
    constexpr U sign = U(K::T::sign);
    constexpr unsigned top = sizeof(U) * 8 - 1;
    const V a = __builtin_elementwise_abs(x);
    const V biased = a * F(0x1.45f306dc9c883p-1) + K::shift;
    const I quadrant = __builtin_bit_cast(I, biased);
    const V n = biased - K::shift;
    // NOTE: the first three products are exact below the fast reduction limit
    V r;
    if constexpr ( K::single ) {
      r = ((a - n * 0x1.922p0f) + n * 0x1.2afp-18f) - n * 0x1.0b4p-34f;
      r -= n * 0x1.84698ap-48f;
    } else {
      r = ((a - n * 0x1.921fb544p0) - n * 0x1.0b4611a6p-34) - n * 0x1.3198a2ep-69;
      r -= n * 0x1.b839a252049c1p-104;
    }
    const V z = r * r;
    V p, q;
    if constexpr ( K::single ) {
      using namespace mkbits::coeff::sin_f32_data;
      p = ((z * S4 + S3) * z + S2) * z + S1;
      q = ((z * C4 + C3) * z + C2) * z + C1;
    } else {
      using namespace mkbits::coeff::sin_f64_data;
      const V w = z * z;
      p = ((z * S6 + S5) * w + (z * S4 + S3)) * w + (z * S2 + S1);
      q = ((z * C6 + C5) * w + (z * C4 + C3)) * w + (z * C2 + C1);
    }
    const V sr = r + r * z * p;
    const V cr = F(1) - (F(0.5) * z - z * z * q);
    const I swap = I{} - (quadrant & U(1));
    const I sin_sign = (__builtin_bit_cast(I, x) ^ (quadrant << (top - 1))) & sign;
    const I cos_sign = ((quadrant + U(1)) << (top - 1)) & sign;
    V ss = __builtin_bit_cast(V, __builtin_bit_cast(I, K::select(swap, cr, sr)) ^ sin_sign);
    V cc = __builtin_bit_cast(V, __builtin_bit_cast(I, K::select(swap, sr, cr)) ^ cos_sign);
    const auto valid = a < F(K::single ? 0x1p11 : 0x1p20);
    // NOTE: pass the vectors by value to keep both outputs in registers on the common path
    if ( !K::all(valid) ) [[unlikely]] {
      const auto corrected = __sincos_large(x, valid, ss, cc);
      ss = corrected.s;
      cc = corrected.c;
    }
    *s = ss;
    *c = cc;
  }
#else
  auto a = simd::__wasm_unpack<F>(x);
  decltype(a) b;
  for ( usize i = 0; i < lanes_v<V>; ++i ) mkbits::trig_ns::sincos<F>(a.lane[i], a.lane[i], b.lane[i]);
  *s = simd::__wasm_pack<V>(a);
  *c = simd::__wasm_pack<V>(b);
#endif
}

template<packed_real V>
[[gnu::always_inline]] inline V
sin(V x) noexcept
{
#if defined(__micron_wasm_simd128)
  V s, c;
  mk::sincos(x, &s, &c);
  return s;
#else
  return simd::__wasm_math_map<elem_t<V>>(x, [](auto a) { return mkbits::trig_ns::sin(a); });
#endif
}

template<packed_real V>
[[gnu::always_inline]] inline V
cos(V x) noexcept
{
#if defined(__micron_wasm_simd128)
  V s, c;
  mk::sincos(x, &s, &c);
  return c;
#else
  return simd::__wasm_math_map<elem_t<V>>(x, [](auto a) { return mkbits::trig_ns::cos(a); });
#endif
}

template<packed_real V>
[[gnu::always_inline]] inline V
tan(V x) noexcept
{
#if defined(__micron_wasm_simd128)
  if constexpr ( sizeof(V) > 16 ) {
    for ( auto &block : x.block ) block = mk::tan(block);
    return x;
  } else {
    V s, c;
    mk::sincos(x, &s, &c);
    return s / c;
  }
#else
  return simd::__wasm_math_map<elem_t<V>>(x, [](auto a) { return mkbits::trig_ns::tan(a); });
#endif
}

template<packed_real V>
inline V
sin_cordic(V x) noexcept
{
  return mk::sin(x);
}

template<packed_real V>
inline V
cos_cordic(V x) noexcept
{
  return mk::cos(x);
}

template<packed_real V>
inline V
tan_cordic(V x) noexcept
{
  return mk::tan(x);
}

template<packed_real V>
inline void
sincos_cordic(V x, V *s, V *c) noexcept
{
  mk::sincos(x, s, c);
}
}      // namespace micron::math::mk
