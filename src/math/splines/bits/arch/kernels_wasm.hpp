//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../../bits/__arch.hpp"

#if defined(__micron_wasm_simd128)
#include "../../../../simd/types.hpp"
#include "../../../bits/impl.hpp"

namespace micron::math::splines::__spline_arch
{
template<typename V>
[[nodiscard, gnu::always_inline]] inline V
__sum_error(V a, V b, V sum) noexcept
{
  const V v = sum - a;
  return (a - (sum - v)) + (b - v);
}

template<typename V>
[[nodiscard]] inline V
__madd(V a, V b, V c) noexcept
{
  using F = typename simd::__wasm_packet_traits<V>::element;
  constexpr F split = sizeof(F) == 4 ? F(0x1p12 + 1) : F(0x1p27 + 1);
  constexpr F limit = sizeof(F) == 4 ? F(0x1p36) : F(0x1p448);
  // keep every partial product normal and recover the exact product residual
  const V at = split * a, bt = split * b;
  const V ah = at - (at - a), bh = bt - (bt - b);
  const V al = a - ah, bl = b - bh;
  const V p = a * b;
  const V pe = (((ah * bh - p) + ah * bl) + al * bh) + al * bl;
  const V s = p + c, se = __sum_error(p, c, s);
  const V low = pe + se;
  // the final addition rounds once if the two residuals combined exactly
  const V aa = __builtin_elementwise_abs(a), ab = __builtin_elementwise_abs(b);
  const auto valid = (aa >= F(1) / limit) & (aa <= limit) & (ab >= F(1) / limit) & (ab <= limit)
                     & (__builtin_elementwise_abs(c) <= limit * limit) & (__sum_error(pe, se, low) == F(0));
  V result = s + low;
  if ( !__builtin_wasm_all_true_i32x4(__builtin_bit_cast(simd::i128, valid)) ) {
    for ( usize i = 0; i < sizeof(V) / sizeof(F); ++i )
      if ( !valid[i] ) result[i] = math::fma<F>(a[i], b[i], c[i]);
  }
  return result;
}

template<ieee754_floating F, usize Degree>
inline void
__polynomial_batch(const poly_coeffs<F, Degree> &p, F origin, const F *__restrict__ x, F *__restrict__ out, usize count) noexcept
{
  using V = typename simd::__wasm_native<F>::type;
  constexpr usize width = sizeof(V) / sizeof(F);
  const V base = simd::__wasm_splat<V>(origin);
  V coeff[Degree + 1];
  for ( usize i = 0; i <= Degree; ++i ) coeff[i] = simd::__wasm_splat<V>(p[i]);
  usize i = 0;
  for ( ; count - i >= width; i += width ) {
    V input;
    __builtin_memcpy(&input, x + i, sizeof(V));
    const V u = input - base;
    V value = coeff[Degree];
    for ( usize k = Degree; k-- > 0; ) value = __madd(value, u, coeff[k]);
    __builtin_memcpy(out + i, &value, sizeof(V));
  }
  for ( ; i < count; ++i ) out[i] = math::horner(p, x[i] - origin);
}

template<ieee754_floating F>
  requires(sizeof(F) == 4 || sizeof(F) == 8)
inline void
cubic_horner_batch(const poly_coeffs<F, 3> &p, F origin, const F *__restrict__ x, F *__restrict__ out, usize count) noexcept
{
  __polynomial_batch(p, origin, x, out, count);
}

template<ieee754_floating F>
  requires(sizeof(F) == 4 || sizeof(F) == 8)
inline void
linear_batch(F origin, F y0, F slope, const F *__restrict__ x, F *__restrict__ out, usize count) noexcept
{
  __polynomial_batch(poly_coeffs<F, 1>{ { y0, slope } }, origin, x, out, count);
}

template<ieee754_floating F>
  requires(sizeof(F) == 4 || sizeof(F) == 8)
inline void
curve_horner(const F *__restrict__ a, const F *__restrict__ b, const F *__restrict__ c, const F *__restrict__ d, F u, F *__restrict__ out,
             usize dimensions) noexcept
{
  using V = typename simd::__wasm_native<F>::type;
  constexpr usize width = sizeof(V) / sizeof(F);
  const V x = simd::__wasm_splat<V>(u);
  const auto load = [](const F *p) {
    V v;
    __builtin_memcpy(&v, p, sizeof(v));
    return v;
  };
  usize i = 0;
  for ( ; dimensions - i >= width; i += width ) {
    V value = __madd(load(d + i), x, load(c + i));
    value = __madd(value, x, load(b + i));
    value = __madd(value, x, load(a + i));
    __builtin_memcpy(out + i, &value, sizeof(value));
  }
  for ( ; i < dimensions; ++i ) {
    F value = math::fma<F>(d[i], u, c[i]);
    value = math::fma<F>(value, u, b[i]);
    out[i] = math::fma<F>(value, u, a[i]);
  }
}

template<ieee754_floating F>
  requires(sizeof(F) == 4 || sizeof(F) == 8)
inline void
packed_curve_horner(const F *__restrict__ coeff, F u, F *__restrict__ out, usize dimensions) noexcept
{
  if ( dimensions ) curve_horner(coeff, coeff + dimensions, coeff + 2 * dimensions, coeff + 3 * dimensions, u, out, dimensions);
}
}      // namespace micron::math::splines::__spline_arch
#endif
