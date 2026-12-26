//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// WARNING: **minimal** NN activation implementation

#include "../concepts.hpp"
#include "../types.hpp"
// x87 evaluates the scalar polynomial in extended precision
#if !defined(MICRON_NO_SIMD) && !defined(__micron_simd_generic) && (!defined(__FLT_EVAL_METHOD__) || __FLT_EVAL_METHOD__ != 2)             \
    && (defined(__micron_x86_sse2) || (defined(__micron_arm_neon) && defined(__micron_arch_arm64)))
#include "../simd/simd.hpp"
#define MICRON_ACTIVATION_PACKETS
#endif
#include "log.hpp"
#include "mk.hpp"

namespace micron
{
namespace math
{
namespace activation
{

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
relu(F x) noexcept
{
  return x > F(0) ? x : F(0);
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
leaky_relu(F x, F alpha = F(0.01)) noexcept
{
  return x > F(0) ? x : alpha * x;
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
elu(F x, F alpha = F(1)) noexcept
{
  return x > F(0) ? x : alpha * mk::exp_ns::expm1<F>(x);
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
gelu(F x) noexcept
{
  constexpr F inv_sqrt2 = F(0.707106781186547524400844362104849039L);
  // The missing positive tail is below half an ulp at erfc = 2.
  constexpr F saturation = sizeof(F) == 4 ? F(6) : sizeof(F) == 8 ? F(9) : F(40);
  if ( x >= saturation ) return x;
  if ( x < F(-40) ) return -F(0);
  // The negative tail remains representable long after erf rounds to -1.
  return F(0.5) * x * mk::special::erfc<F>(-x * inv_sqrt2);
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
gelu_approx(F x) noexcept
{
  constexpr F sqrt_2_over_pi = F(0.7978845608028654);
  if ( x > F(64) ) return x;
  if ( x < F(-64) ) return -F(0);
  const F x3 = x * x * x;
  const F u = sqrt_2_over_pi * (x + F(0.044715) * x3);
  // (1 + tanh(u))/2 equals logistic(2u), without cancellation for u < 0.
  return x * logistic<F>(F(2) * u);
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
silu(F x) noexcept
{
  return x * logistic<F>(x);
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
swish(F x, F beta = F(1)) noexcept
{
  return x * logistic<F>(beta * x);
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
mish(F x) noexcept
{
  return x * mk::hyp::tanh<F>(softplus<F>(x));
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
hard_tanh(F x, F lo = F(-1), F hi = F(1)) noexcept
{
  return x < lo ? lo : (x > hi ? hi : x);
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
softsign(F x) noexcept
{
  return x / (F(1) + mk::manip::fabs<F>(x));
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
hardswish(F x) noexcept
{
  if ( x <= F(-3) ) return F(0);
  if ( x >= F(3) ) return x;
  return x * (x + F(3)) * F(1.0 / 6.0);
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
threshold(F x, F t, F v) noexcept
{
  return x > t ? x : v;
}

namespace detail
{

#if defined(MICRON_ACTIVATION_PACKETS)
#if defined(__micron_x86_avx2)
using gelu_packet = micron::packet4d;
#else
using gelu_packet = micron::packet2d;
#endif
inline constexpr usize gelu_width = sizeof(gelu_packet::bit_width) / sizeof(double);

// Same central erfc rational as the scalar kernel. Advance the numerator
// and denominator independently and retain the two cancellation branches.
template<ieee754_floating F>
inline bool
gelu_central(const F *in, F *out) noexcept
{
  using namespace mkbits::special_ns::__erf_data;
  using P = gelu_packet;
  P input;
  input.uload(in);
  const auto x = input * P(-0.707106781186547524400844362104849039);
  const auto magnitude = x & P(__builtin_bit_cast(double, u64(0x7fffffffffffffff)));
  if ( unsigned(magnitude < P(0.84375)) != (1u << gelu_width) - 1 ) return false;
  // Keep multiply and add in the same expression as the scalar polynomial
  // so both respect the translation unit's contraction policy.
  using lanes = P::bit_width;
  const auto broadcast = [](f64 v) -> lanes { return P(static_cast<double>(v)); };
  const lanes values = x;
  const lanes square = values * values;
  lanes num = broadcast(pp[4]), den = broadcast(qq[5]);
  den = broadcast(qq[4]) + square * den;
  for ( int j = 3; j >= 0; --j ) {
    num = broadcast(pp[j]) + square * num;
    den = broadcast(qq[j]) + square * den;
  }
  double arg[gelu_width], ratio[gelu_width];
  x.get(arg);
  P(num / den).get(ratio);
  for ( usize lane = 0; lane < gelu_width; ++lane ) {
    const F a = arg[lane], y = ratio[lane], ax = a < 0 ? -a : a;
    F erfc;
    if ( ax < F(0x1p-56) )
      erfc = F(1) - a;
    else if ( ax < F(0.25) )
      erfc = F(1) - (a + a * y);
    else {
      F tail = a * y;
      tail += a - F(0.5);
      erfc = F(0.5) - tail;
    }
    out[lane] = F(0.5) * in[lane] * erfc;
  }
  return true;
}
#endif

template<ieee754_floating F>
inline void
gelu_block(const F *in, F *out, usize n) noexcept
{
  // Discrete and quantized samples often repeat. Keep exact bit keys local
  // to this call, and stop probing after 32 distinct misses on continuous data.
  if constexpr ( sizeof(F) == 4 || sizeof(F) == 8 ) {
    using bits = decltype(ieee::to_bits(F{}));

    struct entry {
      bits key;
      F result;
    } slots[32];

    u32 occupied = 0;
    usize probes = 0;
    bool reuse = false;
    for ( usize i = 0; i < n; ) {
#if defined(MICRON_ACTIVATION_PACKETS)
      if constexpr ( sizeof(F) == 8 ) {
        if ( n - i >= gelu_width && gelu_central(in + i, out + i) ) {
          i += gelu_width;
          continue;
        }
      }
#endif
      const F x = in[i];
      entry *save = nullptr;
      if ( n >= 32 && (reuse || probes < 32) ) {
        const auto key = ieee::to_bits(x);
        const auto slot = (u64(key) * 0x9e3779b97f4a7c15ull) >> 59;
        const u32 flag = 1u << slot;
        ++probes;
        if ( (occupied & flag) && slots[slot].key == key ) {
          out[i++] = slots[slot].result;
          reuse = true;
          continue;
        }
        occupied |= flag;
        save = &slots[slot];
        save->key = key;
      }
      const auto result = gelu<F>(x);
      if ( save ) save->result = result;
      out[i++] = result;
    }
  } else
    for ( usize i = 0; i < n; ++i ) out[i] = gelu<F>(in[i]);
}

}      // namespace detail

#undef MICRON_ACTIVATION_PACKETS

template<ieee754_floating F>
inline void
gelu(F *__restrict__ x, usize n) noexcept
{
  detail::gelu_block(x, x, n);
}

template<ieee754_floating F>
inline void
gelu(const F *__restrict__ in, F *__restrict__ out, usize n) noexcept
{
  detail::gelu_block(in, out, n);
}

#define MICRON_ACTIVATION_CONTAINERS(NAME)                                                                                                 \
  template<is_iterable_container C>                                                                                                        \
    requires ieee754_floating<typename C::value_type>                                                                                      \
  [[gnu::flatten]] inline void NAME(C &c) noexcept                                                                                         \
  {                                                                                                                                        \
    NAME<typename C::value_type>(c.begin(), c.size());                                                                                     \
  }                                                                                                                                        \
  template<is_iterable_container C>                                                                                                        \
    requires ieee754_floating<typename C::value_type>                                                                                      \
  [[gnu::flatten]] inline void NAME(const C &in, C &out) noexcept                                                                          \
  {                                                                                                                                        \
    if ( out.size() < in.size() ) return;                                                                                                  \
    if ( in.cbegin() == out.begin() ) return NAME<typename C::value_type>(out.begin(), in.size());                                         \
    NAME<typename C::value_type>(in.cbegin(), out.begin(), in.size());                                                                     \
  }                                                                                                                                        \
  template<typename... Cs>                                                                                                                 \
    requires(sizeof...(Cs) >= 2) && (is_iterable_container<Cs> && ...) && (!micron::is_const_v<Cs> && ...)                                 \
            && (ieee754_floating<typename Cs::value_type> && ...)                                                                          \
  [[gnu::flatten]] inline void NAME(Cs &...cs) noexcept                                                                                    \
  {                                                                                                                                        \
    ((NAME<typename Cs::value_type>(cs.begin(), cs.size())), ...);                                                                         \
  }

#define __micron_activations_bfn(NAME)                                                                                                     \
  template<ieee754_floating F> [[gnu::flatten]] inline void NAME(F *__restrict__ x, usize n) noexcept                                      \
  {                                                                                                                                        \
    for ( usize i = 0; i < n; ++i ) x[i] = NAME<F>(x[i]);                                                                                  \
  }                                                                                                                                        \
  template<ieee754_floating F> [[gnu::flatten]] inline void NAME(const F *__restrict__ in, F *__restrict__ out, usize n) noexcept          \
  {                                                                                                                                        \
    for ( usize i = 0; i < n; ++i ) out[i] = NAME<F>(in[i]);                                                                               \
  }                                                                                                                                        \
  MICRON_ACTIVATION_CONTAINERS(NAME)

__micron_activations_bfn(relu);
MICRON_ACTIVATION_CONTAINERS(gelu);
__micron_activations_bfn(gelu_approx);
__micron_activations_bfn(silu);
__micron_activations_bfn(mish);
__micron_activations_bfn(softsign);
__micron_activations_bfn(hardswish);

#undef __micron_activations_bfn
#undef MICRON_ACTIVATION_CONTAINERS

template<ieee754_floating F>
[[gnu::flatten]] inline void
leaky_relu(F *__restrict__ x, usize n, F alpha = F(0.01)) noexcept
{
  for ( usize i = 0; i < n; ++i ) x[i] = leaky_relu<F>(x[i], alpha);
}

template<ieee754_floating F>
[[gnu::flatten]] inline void
leaky_relu(const F *__restrict__ in, F *__restrict__ out, usize n, F alpha = F(0.01)) noexcept
{
  for ( usize i = 0; i < n; ++i ) out[i] = leaky_relu<F>(in[i], alpha);
}

template<is_iterable_container C>
  requires ieee754_floating<typename C::value_type>
[[gnu::flatten]] inline void
leaky_relu(C &c, typename C::value_type alpha = typename C::value_type(0.01)) noexcept
{
  leaky_relu<typename C::value_type>(c.begin(), c.size(), alpha);
}

template<is_iterable_container C>
  requires ieee754_floating<typename C::value_type>
[[gnu::flatten]] inline void
leaky_relu(const C &in, C &out, typename C::value_type alpha = typename C::value_type(0.01)) noexcept
{
  if ( out.size() < in.size() ) return;
  if ( in.cbegin() == out.begin() ) return leaky_relu<typename C::value_type>(out.begin(), in.size(), alpha);
  leaky_relu<typename C::value_type>(in.cbegin(), out.begin(), in.size(), alpha);
}

template<typename C, typename... Cs>
  requires(sizeof...(Cs) >= 1) && is_iterable_container<C> && (is_iterable_container<Cs> && ...) && (!micron::is_const_v<C>)
          && (!micron::is_const_v<Cs> && ...) && ieee754_floating<typename C::value_type>
[[gnu::flatten]] inline void
leaky_relu(typename C::value_type alpha, C &c, Cs &...cs) noexcept
{
  leaky_relu<typename C::value_type>(c.begin(), c.size(), alpha);
  ((leaky_relu<typename Cs::value_type>(cs.begin(), cs.size(), typename Cs::value_type(alpha))), ...);
}

template<typename... Cs>
  requires(sizeof...(Cs) >= 2) && (is_iterable_container<Cs> && ...) && (!micron::is_const_v<Cs> && ...)
          && (ieee754_floating<typename Cs::value_type> && ...)
[[gnu::flatten]] inline void
leaky_relu(Cs &...cs) noexcept
{
  ((leaky_relu<typename Cs::value_type>(cs.begin(), cs.size(), typename Cs::value_type(0.01))), ...);
}

template<ieee754_floating F>
[[gnu::flatten]] inline void
elu(F *__restrict__ x, usize n, F alpha = F(1)) noexcept
{
  for ( usize i = 0; i < n; ++i ) x[i] = elu<F>(x[i], alpha);
}

template<ieee754_floating F>
[[gnu::flatten]] inline void
elu(const F *__restrict__ in, F *__restrict__ out, usize n, F alpha = F(1)) noexcept
{
  for ( usize i = 0; i < n; ++i ) out[i] = elu<F>(in[i], alpha);
}

template<is_iterable_container C>
  requires ieee754_floating<typename C::value_type>
[[gnu::flatten]] inline void
elu(C &c, typename C::value_type alpha = typename C::value_type(1)) noexcept
{
  elu<typename C::value_type>(c.begin(), c.size(), alpha);
}

template<is_iterable_container C>
  requires ieee754_floating<typename C::value_type>
[[gnu::flatten]] inline void
elu(const C &in, C &out, typename C::value_type alpha = typename C::value_type(1)) noexcept
{
  if ( out.size() < in.size() ) return;
  if ( in.cbegin() == out.begin() ) return elu<typename C::value_type>(out.begin(), in.size(), alpha);
  elu<typename C::value_type>(in.cbegin(), out.begin(), in.size(), alpha);
}

template<typename C, typename... Cs>
  requires(sizeof...(Cs) >= 1) && is_iterable_container<C> && (is_iterable_container<Cs> && ...) && (!micron::is_const_v<C>)
          && (!micron::is_const_v<Cs> && ...) && ieee754_floating<typename C::value_type>
[[gnu::flatten]] inline void
elu(typename C::value_type alpha, C &c, Cs &...cs) noexcept
{
  elu<typename C::value_type>(c.begin(), c.size(), alpha);
  ((elu<typename Cs::value_type>(cs.begin(), cs.size(), typename Cs::value_type(alpha))), ...);
}

template<typename... Cs>
  requires(sizeof...(Cs) >= 2) && (is_iterable_container<Cs> && ...) && (!micron::is_const_v<Cs> && ...)
          && (ieee754_floating<typename Cs::value_type> && ...)
[[gnu::flatten]] inline void
elu(Cs &...cs) noexcept
{
  ((elu<typename Cs::value_type>(cs.begin(), cs.size(), typename Cs::value_type(1))), ...);
}

};      // namespace activation
};      // namespace math
};      // namespace micron
