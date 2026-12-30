//  copyright since 2026 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file
#pragma once
#include "../../../math/bits/coeff/log_f32.hpp"
#include "../../../math/bits/coeff/log_f64.hpp"
#include "../simd/types.hpp"
#include "real.hpp"

namespace micron::wasm::math
{
enum class __op { exp, exp2, exp10, expm1, log, log2, log10, log1p };

#if defined(__micron_wasm_simd128)
template<typename V> struct __kernel {
  using F = typename simd::__wasm_packet_traits<V>::element;
  using T = format<F>;
  using U = typename T::uint_type;
  using I = typename simd::__wasm_native<U>::type;
  using S = typename simd::__wasm_native<micron::make_signed_t<U>>::type;
  static constexpr bool single = sizeof(F) == 4;
  static constexpr F shift = single ? F(0x1.8p23) : F(0x1.8p52);
  static constexpr F ln2 = F(0x1.62e42fefa39efp-1);
  static constexpr F inv_ln2 = F(0x1.71547652b82fep+0);
  static constexpr F ln2_hi = single ? F(0x1.62e4p-1) : F(0x1.62e42fefa4p-1);
  static constexpr F ln2_lo = single ? F(0x1.7f7d1cf79abcap-20) : F(-0x1.8432a1b0e2634p-43);

  template<typename Mask>
  static inline bool
  all(Mask valid) noexcept
  {
    return __builtin_wasm_all_true_i32x4(__builtin_bit_cast(simd::i128, valid));
  }

  template<typename Mask>
  static inline V
  select(Mask condition, V a, V b) noexcept
  {
    return __builtin_bit_cast(V, __builtin_wasm_bitselect(__builtin_bit_cast(simd::i128, a), __builtin_bit_cast(simd::i128, b),
                                                          __builtin_bit_cast(simd::i128, condition)));
  }

  template<typename Mask, typename Fn>
  [[gnu::noinline, gnu::cold]] static V
  repair(V x, V y, Mask valid, Fn scalar) noexcept
  {
    for ( unsigned i = 0; i < sizeof(V) / sizeof(F); ++i )
      if ( !valid[i] ) y[i] = scalar(x[i]);
    return y;
  }

  template<__op Op, typename Fn>
  static inline V
  exponential(V x, Fn scalar) noexcept
  {
    // NOTE: rounding into the low significand bits avoids a packed double to integer conversion
    constexpr F mul = Op == __op::exp2 ? F(1) : Op == __op::exp10 ? F(0x1.a934f0979a371p+1) : inv_ln2;
    const V biased = x * mul + shift;
    const V n = biased - shift;
    const V scale = __builtin_bit_cast(V, (__builtin_bit_cast(I, biased) + U(T::bias)) << T::mantissa);
    V r;
    if constexpr ( Op == __op::exp2 ) {
      r = (x - n) * ln2;
    } else if constexpr ( Op == __op::exp10 ) {
      constexpr F high = single ? F(0x1.3442p-2) : F(0x1.34413509f8p-2);
      constexpr F low = single ? F(-0x1.95ec10c0219dcp-19) : F(-0x1.80433b83b532ap-44);
      r = ((x - n * high) - n * low) * F(0x1.26bb1bbb55516p+1);
    } else {
      r = (x - n * ln2_hi) - n * ln2_lo;
    }

    // NOTE: even and odd taylor terms on the half log two interval
    const V z = r * r;
    V even, odd;
    if constexpr ( single ) {
      even = z * F(1.0 / 40320) + F(1.0 / 720);
      odd = z * F(1.0 / 5040) + F(1.0 / 120);
    } else {
      even = z * F(1.0 / 87178291200) + F(1.0 / 479001600);
      odd = z * F(1.0 / 6227020800) + F(1.0 / 39916800);
      even = (even * z + F(1.0 / 3628800)) * z + F(1.0 / 40320);
      odd = (odd * z + F(1.0 / 362880)) * z + F(1.0 / 5040);
      even = even * z + F(1.0 / 720);
      odd = odd * z + F(1.0 / 120);
    }
    even = (even * z + F(1.0 / 24)) * z + F(0.5);
    odd = odd * z + F(1.0 / 6);
    const V delta = r + z * (even + r * odd);
    V y;
    if constexpr ( Op == __op::expm1 ) {
      y = select(x == F(0), x, (scale - F(1)) + scale * delta);
    } else {
      y = scale * (F(1) + delta);
    }
    const auto valid = (n >= F(1 - T::bias)) & (n <= F(T::bias));
    if ( !all(valid) ) [[unlikely]]
      return repair(x, y, valid, scalar);
    return y;
  }

  template<__op Op, typename Fn>
  static inline V
  logarithm(V x, Fn scalar) noexcept
  {
    const V u = Op == __op::log1p ? x + F(1) : x;
    // NOTE: choose the exponent so that the mantissa lies between reciprocal root two and root two
    constexpr U offset = __builtin_bit_cast(U, F(0x1.6a09e667f3bcdp-1));
    const I e = (__builtin_bit_cast(I, u) - offset) & ~U(T::fraction);
    const V m = __builtin_bit_cast(V, __builtin_bit_cast(I, u) - e);
    const I k = __builtin_bit_cast(I, __builtin_bit_cast(S, e) >> T::mantissa);
    const V n = __builtin_bit_cast(V, k + __builtin_bit_cast(U, shift)) - shift;
    const V f = m - F(1);
    const V s = f / (F(2) + f);
    const V z = s * s, w = z * z;
    V p, q;
    if constexpr ( single ) {
      using namespace micron::math::mkbits::coeff::log_f32_data;
      p = w * Lg4 + Lg2;
      q = w * Lg3 + Lg1;
    } else {
      using namespace micron::math::mkbits::coeff::log_f64_data;
      p = (w * Lg6 + Lg4) * w + Lg2;
      q = ((w * Lg7 + Lg5) * w + Lg3) * w + Lg1;
    }
    const V half = F(0.5) * f * f;
    const V log_m = f - (half - s * (half + (w * p + z * q)));
    V y;
    if constexpr ( Op == __op::log2 ) {
      y = n + log_m * inv_ln2;
    } else {
      y = n * ln2_hi + (log_m + n * ln2_lo);
      if constexpr ( Op == __op::log10 ) y *= F(0x1.bcb7b1526e50ep-2);
      if constexpr ( Op == __op::log1p ) y = select(u == F(1), x, y - ((u - F(1)) - x) / u);
    }
    const auto valid = (u >= from<F>(T::implicit)) & (__builtin_bit_cast(I, u) != U(T::infinity));
    if ( !all(valid) ) [[unlikely]]
      return repair(x, y, valid, scalar);
    return y;
  }
};
#endif

template<__op Op, typename V, typename Fn>
inline V
__numeric(V x, Fn scalar) noexcept
{
#if defined(__micron_wasm_simd128)
  if constexpr ( sizeof(V) > 16 ) {
    for ( auto &block : x.block ) block = __numeric<Op>(block, scalar);
    return x;
  } else if constexpr ( Op <= __op::expm1 ) {
    return __kernel<V>::template exponential<Op>(x, scalar);
  } else {
    return __kernel<V>::template logarithm<Op>(x, scalar);
  }
#else
  using F = typename simd::__wasm_packet_traits<V>::element;
  auto unpacked = simd::__wasm_unpack<F>(x);
  for ( auto &lane : unpacked.lane ) lane = scalar(lane);
  return simd::__wasm_pack<V>(unpacked);
#endif
}
}
