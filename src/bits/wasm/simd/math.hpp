// Copyright (c) 2026- David Lucius Severus
// Distributed under the Boost Software License, Version 1.0.
// See accompanying file LICENSE_1_0.txt or http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../../../math/bits/sqrt.hpp"
#include "../../../math/generic.hpp"
#include "../math/packed_numeric.hpp"
#include "types.hpp"

namespace micron::simd
{
template<typename B>
concept __wasm_real_packet = is_simd_type<B> && micron::is_floating_point_v<typename __wasm_packet_traits<B>::element>;

template<typename F, is_simd_type B, typename Fn>
inline B
__wasm_math_map(B value, Fn fn) noexcept
{
  auto a = __wasm_unpack<F>(value);
  for ( auto &x : a.lane ) x = fn(x);
  return __wasm_pack<B>(a);
}

template<bool Inverse, bool PositiveZero = false, __wasm_real_packet B>
[[gnu::always_inline]] inline B
__wasm_sqrt(B value) noexcept
{
  using F = typename __wasm_packet_traits<B>::element;
#if defined(__micron_wasm_simd128)
  if constexpr ( sizeof(B) > 16 ) {
    for ( auto &block : value.block ) block = __wasm_sqrt<Inverse, PositiveZero>(block);
    return value;
  } else {
    const B root = __builtin_elementwise_sqrt(value);
    if constexpr ( !Inverse ) return root;
    // the math kernel maps both zeros to positive infinity
    if constexpr ( PositiveZero ) return F(1) / __builtin_elementwise_abs(root);
    return F(1) / root;
  }
#else
  return __wasm_math_map<F>(value, [](F x) {
    if constexpr ( PositiveZero ) return math::mkbits::sqrt_ns::rsqrt(x);
    const F root = wasm::math::sqrt(x);
    return Inverse ? F(1) / root : root;
  });
#endif
}

template<bool Inverse, __wasm_real_packet B>
[[gnu::always_inline]] inline B
__wasm_cbrt(B value) noexcept
{
  using F = typename __wasm_packet_traits<B>::element;
#if defined(__micron_wasm_simd128)
  if constexpr ( sizeof(B) > 16 ) {
    for ( auto &block : value.block ) block = __wasm_cbrt<Inverse>(block);
    return value;
  } else {
    namespace impl = math::mkbits::sqrt_ns::__cbrt_impl;
    using K = wasm::math::__kernel<B>;
    using I = typename K::I;
    using S = typename K::S;
    using T = math::ieee::traits<F>;
    const I raw = __builtin_bit_cast(I, value);
    const I mag = raw & ~T::sign_mask;
    const auto valid = __builtin_bit_cast(S, mag + T::implicit_one) >= micron::make_signed_t<typename K::U>(T::implicit_one * 2);
    const B seed = __builtin_bit_cast(B, impl::seed<F>(mag) | (raw & T::sign_mask));
    B root = impl::refine<F>(K::select(valid, value, B{}), seed);
    if ( !K::all(valid) ) [[unlikely]] root = K::repair(value, root, valid, [](F x) { return impl::special(x); });
    if constexpr ( Inverse ) return F(1) / root;
    return root;
  }
#else
  return __wasm_math_map<F>(value, [](F x) {
    const F root = math::mkbits::sqrt_ns::cbrt(x);
    return Inverse ? F(1) / root : root;
  });
#endif
}

template<typename F, is_simd_type B, typename Fn>
inline B
__wasm_math_zip(B a, B b, Fn fn) noexcept
{
  auto av = __wasm_unpack<F>(a);
  const auto bv = __wasm_unpack<F>(b);
  for ( usize i = 0; i < sizeof(B) / sizeof(F); ++i ) av.lane[i] = fn(av.lane[i], bv.lane[i]);
  return __wasm_pack<B>(av);
}

template<typename F, is_simd_type B, typename M>
inline B
__wasm_math_mask(B src, M mask, B value) noexcept
{
  auto out = __wasm_unpack<F>(src);
  const auto v = __wasm_unpack<F>(value);
  for ( usize i = 0; i < sizeof(B) / sizeof(F); ++i )
    if ( (u64(mask) >> i) & 1 ) out.lane[i] = v.lane[i];
  return __wasm_pack<B>(out);
}

#define __MC_WASM_EVAL1(NAME, BODY)                                                                                                        \
  template<__wasm_real_packet B> inline B NAME(B value) noexcept                                                                           \
  {                                                                                                                                        \
    using F [[maybe_unused]] = typename __wasm_packet_traits<B>::element;                                                                  \
    return BODY;                                                                                                                           \
  }                                                                                                                                        \
  template<__wasm_real_packet B, typename M> inline B mask_##NAME(B src, M k, B value) noexcept                                            \
  {                                                                                                                                        \
    return __wasm_math_mask<typename __wasm_packet_traits<B>::element>(src, k, NAME(value));                                               \
  }                                                                                                                                        \
  template<__wasm_real_packet B, typename M> inline B maskz_##NAME(M k, B value) noexcept                                                  \
  {                                                                                                                                        \
    return __wasm_math_mask<typename __wasm_packet_traits<B>::element>(B{}, k, NAME(value));                                               \
  }
#define __MC_WASM_MATH1(NAME, BODY) __MC_WASM_EVAL1(NAME, __wasm_math_map<F>(value, [](F x) { return BODY; }))
#define __MC_WASM_NUMERIC(NAME, NS)                                                                                                        \
  __MC_WASM_EVAL1(NAME, wasm::math::__numeric<wasm::math::__op::NAME>(value, [](F x) { return math::mkbits::NS::NAME<F>(x); }))
__MC_WASM_EVAL1(sqrt, __wasm_sqrt<false>(value))
__MC_WASM_EVAL1(cbrt, __wasm_cbrt<false>(value))
__MC_WASM_EVAL1(invsqrt, __wasm_sqrt<true>(value))
__MC_WASM_EVAL1(invcbrt, __wasm_cbrt<true>(value))
__MC_WASM_MATH1(rcp14, F(1) / x)
__MC_WASM_EVAL1(rsqrt14, __wasm_sqrt<true>(value))
__MC_WASM_NUMERIC(exp, exp_ns)
__MC_WASM_NUMERIC(exp2, exp_ns)
__MC_WASM_NUMERIC(exp10, exp_ns)
__MC_WASM_NUMERIC(expm1, exp_ns)
__MC_WASM_NUMERIC(log, log_ns)
__MC_WASM_NUMERIC(log2, log_ns)
__MC_WASM_NUMERIC(log10, log_ns)
__MC_WASM_NUMERIC(log1p, log_ns)
__MC_WASM_MATH1(logb, math::mkbits::manip::logb<F>(x))
__MC_WASM_MATH1(ceil, math::mkbits::round_ns::ceil<F>(x))
__MC_WASM_MATH1(floor, math::mkbits::round_ns::floor<F>(x))
__MC_WASM_MATH1(trunc, math::mkbits::round_ns::trunc<F>(x))
__MC_WASM_MATH1(rint, math::mkbits::round_ns::rint<F>(x))
__MC_WASM_MATH1(nearbyint, math::mkbits::round_ns::rint<F>(x))
__MC_WASM_EVAL1(svml_sqrt, __wasm_sqrt<false>(value))
__MC_WASM_MATH1(svml_ceil, math::mkbits::round_ns::ceil<F>(x))
__MC_WASM_MATH1(svml_floor, math::mkbits::round_ns::floor<F>(x))
__MC_WASM_MATH1(svml_round, math::mkbits::round_ns::round<F>(x))
#undef __MC_WASM_MATH1
#undef __MC_WASM_NUMERIC
#undef __MC_WASM_EVAL1
#define __MC_WASM_MATH2(NAME, BODY)                                                                                                        \
  template<__wasm_real_packet B> inline B NAME(B a, B b) noexcept                                                                          \
  {                                                                                                                                        \
    using F = typename __wasm_packet_traits<B>::element;                                                                                   \
    return __wasm_math_zip<F>(a, b, [](F x, F y) { return BODY; });                                                                        \
  }                                                                                                                                        \
  template<__wasm_real_packet B, typename M> inline B mask_##NAME(B src, M k, B a, B b) noexcept                                           \
  {                                                                                                                                        \
    return __wasm_math_mask<typename __wasm_packet_traits<B>::element>(src, k, NAME(a, b));                                                \
  }
__MC_WASM_MATH2(min, x < y ? x : y)
__MC_WASM_MATH2(max, x > y ? x : y)
__MC_WASM_MATH2(pow, math::mkbits::pow_ns::pow<F>(x, y))
__MC_WASM_MATH2(hypot, math::mkbits::sqrt_ns::hypot<F>(x, y))
#undef __MC_WASM_MATH2
#define __MC_WASM_INT_MATH(F, N)                                                                                                           \
  template<is_simd_type B> inline B min_##F##N(B a, B b) noexcept                                                                          \
  {                                                                                                                                        \
    return __wasm_math_zip<F##N>(a, b, [](F##N x, F##N y) { return x < y ? x : y; });                                                      \
  }                                                                                                                                        \
  template<is_simd_type B> inline B max_##F##N(B a, B b) noexcept                                                                          \
  {                                                                                                                                        \
    return __wasm_math_zip<F##N>(a, b, [](F##N x, F##N y) { return x > y ? x : y; });                                                      \
  }                                                                                                                                        \
  template<is_simd_type B> inline F##N reduce_min_##F##N(B a) noexcept                                                                     \
  {                                                                                                                                        \
    auto v = __wasm_unpack<F##N>(a);                                                                                                       \
    F##N r = v.lane[0];                                                                                                                    \
    for ( auto x : v.lane )                                                                                                                \
      if ( x < r ) r = x;                                                                                                                  \
    return r;                                                                                                                              \
  }                                                                                                                                        \
  template<is_simd_type B> inline F##N reduce_max_##F##N(B a) noexcept                                                                     \
  {                                                                                                                                        \
    auto v = __wasm_unpack<F##N>(a);                                                                                                       \
    F##N r = v.lane[0];                                                                                                                    \
    for ( auto x : v.lane )                                                                                                                \
      if ( x > r ) r = x;                                                                                                                  \
    return r;                                                                                                                              \
  }
__MC_WASM_INT_MATH(i, 8)
__MC_WASM_INT_MATH(i, 16)
__MC_WASM_INT_MATH(i, 32)
__MC_WASM_INT_MATH(i, 64)
__MC_WASM_INT_MATH(u, 8)
__MC_WASM_INT_MATH(u, 16)
__MC_WASM_INT_MATH(u, 32)
__MC_WASM_INT_MATH(u, 64)
#undef __MC_WASM_INT_MATH
#define __MC_WASM_ABS(N)                                                                                                                   \
  template<is_simd_type B> inline B abs_##N(B a) noexcept                                                                                  \
  {                                                                                                                                        \
    return __wasm_math_map<i##N>(a, [](i##N x) { return x < 0 ? i##N(u##N(0) - u##N(x)) : x; });                                           \
  }                                                                                                                                        \
  template<is_simd_type B, typename M> inline B mask_abs_##N(B src, M k, B a) noexcept                                                     \
  {                                                                                                                                        \
    return __wasm_math_mask<i##N>(src, k, abs_##N(a));                                                                                     \
  }                                                                                                                                        \
  template<is_simd_type B, typename M> inline B maskz_abs_##N(M k, B a) noexcept { return __wasm_math_mask<i##N>(B{}, k, abs_##N(a)); }
__MC_WASM_ABS(8)
__MC_WASM_ABS(16)
__MC_WASM_ABS(32)
__MC_WASM_ABS(64)
#undef __MC_WASM_ABS

template<is_simd_type B>
inline B
abs(B a) noexcept
{
  return abs_32(a);
}

template<__wasm_real_packet B>
inline B
round(B a, int mode) noexcept
{
  switch ( mode & 7 ) {
  case 1:
    return floor(a);
  case 2:
    return ceil(a);
  case 3:
    return trunc(a);
  default:
    return rint(a);
  }
}

template<__wasm_real_packet B>
inline B
sqrt_round(B a, int) noexcept
{
  return sqrt(a);
}

template<__wasm_real_packet B>
inline B
min_round(B a, B b, int) noexcept
{
  return min(a, b);
}

template<__wasm_real_packet B>
inline B
max_round(B a, B b, int) noexcept
{
  return max(a, b);
}

inline f128
rcp_ps(f128 a) noexcept
{
  return rcp14(a);
}

inline f128
rsqrt_ps(f128 a) noexcept
{
  return rsqrt14(a);
}
};      // namespace micron::simd
