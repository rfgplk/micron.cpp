//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__arch.hpp"

#if defined(__micron_math_packed) && !defined(__micron_simd_generic) && !defined(__micron_arch_wasm_any)
#include "log.hpp"
#include "sqrt.hpp"

__micron_diagnostic_push __micron_diagnostic_ignored("-Wignored-attributes") __micron_push_options __micron_optimize_no_fast_math
    namespace micron::math::mk
{
  namespace __root_simd
  {
  using __log_simd::__madd;
  using __log_simd::__splat;

  // correct the last bit when fast math lowers packed division to a reciprocal estimate
  template<packed_real V>
  [[gnu::always_inline]] inline V
  __reciprocal(V x) noexcept
  {
    const V y = elem_t<V>(1) / x;
#if defined(__micron_fast_math) && defined(__micron_x86_fma)
    if constexpr ( sizeof(elem_t<V>) == 4 ) {
      const V one = V{} + 1.0f;
#if defined(__micron_x86_avx512f)
      if constexpr ( sizeof(V) == 64 )
        return simd::fma::fma_f32_v512(y, simd::fma::fnma_f32_v512(x, y, one), y);
      else
#endif
        return simd::fma::fma_f32(y, simd::fma::fnma_f32(x, y, one), y);
    }
#endif
    return y;
  }

  // interpolate the quadratic remainder of exp at chebyshev nodes on plus or minus forty five hundredths
  template<packed_real V>
  [[gnu::always_inline]] inline V
  __exp(V x) noexcept
  {
    using F = elem_t<V>;
    const auto pair = [x](F a, F b) { return __madd(x, __splat<V>(b), __splat<V>(a)); };
    const V z = x * x;
    const V w = z * z;
    const V p = pair(F(0.5), F(1.0 / 6));
    V poly;
    if constexpr ( sizeof(F) == 4 ) {
      const V q = pair(0x1.555422p-5f, 0x1.111088p-7f);
      const V h = pair(0x1.6e119ap-10f, 0x1.a1dc54p-13f);
      poly = __madd(w, h, __madd(z, q, p));
    } else {
      const V q = pair(0x1.5555555555569p-5, 0x1.1111111111116p-7);
      const V h = pair(0x1.6c16c16c0dd39p-10, 0x1.a01a01a0153eep-13);
      const V a = pair(0x1.a01a01cf21375p-16, 0x1.71de3a6e7f998p-19);
      const V b = pair(0x1.27e48b859f4f8p-22, 0x1.ae63df1e69f9bp-26);
      const V c = pair(0x1.1fe320dd942d2p-29, 0x1.622a45aba0770p-33);
      poly = __madd(w * w, __madd(z, c, b), __madd(w, __madd(z, a, h), __madd(z, q, p)));
    }
    return F(1) + __madd(z, poly, x);
  }

  template<packed_real V, typename I>
  [[gnu::always_inline]] inline V
  __normal(I mag, i64 n) noexcept
  {
#if defined(__micron_compiler_clang)
#pragma clang fp reassociate(off)
#endif
    using F = elem_t<V>;
    using T = ieee::traits<F>;
    using U = typename T::uint_type;
    constexpr U origin = ieee::to_bits(F(2.0 / 3.0));
    constexpr F unit = F(T::implicit_one);
    constexpr F bias = F(1.5) * unit;
    const I t = mag + (ieee::to_bits(F(1)) - origin);
    const V r = bits::bit_cast<V>((t & T::mant_mask) + origin) - F(1);
    const V k = bits::bit_cast<V>((t >> T::mant_bits) | ieee::to_bits(unit)) - F(unit + T::exp_bias);

    // round the exponent quotient before taking the logarithm so its remainder stays bounded by half the degree
    const V inv = __splat<V>(F(1) / F(n));
    const V shifted = __madd(k, inv, __splat<V>(bias));
    const V rem = k - (shifted - bias) * F(n);
    const V l = __log_simd::__eval<0>(r, rem);
    const V y = __exp(l * inv);
    return bits::bit_cast<V>(bits::bit_cast<I>(y) + (bits::bit_cast<I>(shifted) << T::mant_bits));
  }

  template<packed_real V, typename Mask>
  [[gnu::cold, gnu::noinline]] inline V
  __repair(V x, V y, i64 n, Mask bad) noexcept
  {
    for ( usize i = 0; i < lanes_v<V>; ++i )
      if ( bad[i] ) y[i] = mkbits::sqrt_ns::nth_root(x[i], n);
    return y;
  }
  }      // namespace __root_simd

  template<packed_real V> [[nodiscard, gnu::always_inline]] inline V nth_root(V x, i64 n) noexcept
  {
    using F = elem_t<V>;
    using T = ieee::traits<F>;
    using U = typename T::uint_type;
    typedef U I __attribute__((vector_size(sizeof(V))));
    typedef micron::make_signed_t<U> S __attribute__((vector_size(sizeof(V))));
    if ( n == 1 ) return x;
    if ( n == 0 ) return bits::bit_cast<V>(I{} + ieee::to_bits(ieee::qnan_v<F>()));
    if ( n == 3 ) return mk::cbrt(x);
    const I raw = bits::bit_cast<I>(x);
    const I mag = raw & ~T::sign_mask;
    auto bad = bits::bit_cast<S>(mag + T::implicit_one) < micron::make_signed_t<U>(T::implicit_one * 2);
    V y;
    if ( n == 2 || n == 4 || n == -2 ) {
      const auto s = mk::sqrt(x);
      y = n == 4 ? mk::sqrt(s) : n == 2 ? s : __root_simd::__reciprocal(s);
    } else if ( n == -1 ) {
      y = __root_simd::__reciprocal(x);
      bad |= bits::bit_cast<S>(mag) >= micron::make_signed_t<U>(T::exp_mask - 2 * T::implicit_one);
    } else {
#if defined(__micron_x86_avx2)
      if constexpr ( sizeof(V) == 16 ) {
        using W = micron::conditional_t<sizeof(F) == 4, simd::f256, simd::d256>;

        struct pair {
          V lo, hi;
        };

        return bits::bit_cast<pair>(nth_root(bits::bit_cast<W>(pair{ x, x }), n)).lo;
      } else if constexpr ( sizeof(V) == 64 ) {
        using W = micron::conditional_t<sizeof(F) == 4, simd::f256, simd::d256>;

        struct pair {
          W lo, hi;
        };

        const auto h = bits::bit_cast<pair>(x);
        return bits::bit_cast<V>(pair{ nth_root(h.lo, n), nth_root(h.hi, n) });
      } else
#endif
      {
        const auto root = __root_simd::__normal<V>(mag, n);
        y = bits::bit_cast<V>(bits::bit_cast<I>(root) | (raw & T::sign_mask));
        if ( !(n & 1) ) {
          const I neg = bits::bit_cast<I>(bits::bit_cast<S>(raw) < 0);
          y = bits::bit_cast<V>(bits::bit_cast<I>(root) | (neg & (T::exp_mask | T::quiet_nan_bit)));
        }
      }
    }
    if ( __cbrt_any(bad) ) [[unlikely]]
      return __root_simd::__repair(x, y, n, bad);
    return y;
  }
}

__micron_pop_options __micron_diagnostic_pop
#endif
