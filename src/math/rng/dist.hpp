//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// rng distributions
//   uniform_real(rng) [0, 1)
//   uniform_real(rng, lo, hi)
//   uniform_int(rng, lo, hi)
//   bernoulli(rng, p)
//   normal(rng) N(0,1)
//   exp_dist(rng, lambda)
//   poisson(rng, lambda)

#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../discrete_distributions.hpp"
#include "../generic.hpp"
#include "../log.hpp"
#include "../mk.hpp"
#include "../sqrt.hpp"
#include "engines.hpp"
#include "ziggurat.hpp"

namespace micron
{
namespace math
{
namespace rng
{
namespace dist
{

template<ieee754_floating F, rng_concept Rng> [[nodiscard]] inline F uniform_open_real(Rng &g) noexcept;

namespace __impl
{

inline constexpr usize __factorial_count = 128;

struct __poisson_cache {
  f64 lambda;
  f64 cutoff;
  f64 log_lambda;
  f64 b;
  f64 a;
  f64 inv_alpha;
  f64 vr;
  bool valid;
  bool small;

  constexpr explicit __poisson_cache(f64 rate) noexcept
      : lambda(rate), cutoff(0.0), log_lambda(0.0), b(0.0), a(0.0), inv_alpha(0.0), vr(0.0),
        valid(rate > 0.0 && rate < 0x1p63 && math::ieee::is_finite(rate)), small(rate < 10.0)
  {
    if ( !valid ) return;
    if ( small ) {
      cutoff = math::fexp(-rate);
      return;
    }
    const f64 root = math::fsqrt(rate);
    if ( rate < __factorial_count ) log_lambda = math::flog(rate);
    b = 0.931 + 2.53 * root;
    a = -0.059 + 0.02483 * b;
    inv_alpha = 1.1239 + 1.1328 / (b - 3.4);
    vr = 0.9277 - 3.6224 / (b - 2.0);
  }
};

[[nodiscard, gnu::noinline]] inline bool
__poisson_accept(i64 k, f64 us, f64 v, const __poisson_cache &p) noexcept
{
  struct log_factorials {
    f64 values[__factorial_count]{};
  };

  static constexpr auto table = [] consteval {
    log_factorials result;
    f64 factorial = 1.0;
    for ( usize i = 2; i < __factorial_count; ++i ) {
      factorial *= f64(i);
      result.values[i] = math::mkbits::log_ns::log_f64(factorial);
    }
    return result;
  }();

  // NOTE: combine the positive ratio before taking one logarithm
  // NOTE: use the deviance formula when large terms could cancel near the mode
  const f64 square = us * us;
  const f64 lhs = math::flog(v * p.inv_alpha * square / (p.a + p.b * square));
  if ( u64(k) < __factorial_count && p.lambda < __factorial_count ) return lhs <= -p.lambda + f64(k) * p.log_lambda - table.values[k];
  return lhs <= math::statistics::detail::poisson_log_mass(u64(k), p.lambda);
}

template<typename I, rng_concept Rng>
[[nodiscard]] inline I
__poisson_cached(Rng &g, const __poisson_cache &p) noexcept
{
  if ( !p.valid ) return I(0);
  if ( p.small ) {
    I k = 0;
    f64 product = 1.0;
    do {
      ++k;
      product *= uniform_open_real<f64>(g);
    } while ( product > p.cutoff );
    return I(k - 1);
  }

  for ( ;; ) {
    const f64 u = uniform_open_real<f64>(g) - 0.5;
    const f64 v = uniform_open_real<f64>(g);
    const f64 us = 0.5 - (u < 0.0 ? -u : u);
    if ( us < 0.013 && v > us ) continue;
    const f64 candidate = (2.0 * p.a / us + p.b) * u + p.lambda + 0.43;
    if ( !(candidate >= 0.0 && candidate < 0x1p63) ) continue;
    const i64 k = i64(candidate);
    if ( us >= 0.07 && v <= p.vr ) return I(k);
    if ( __poisson_accept(k, us, v, p) ) return I(k);
  }
}

};      // namespace __impl

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// uniform_real
template<ieee754_floating F = f64, rng_concept Rng>
[[nodiscard, gnu::always_inline]] inline F
uniform_real(Rng &g) noexcept
{
  if constexpr ( sizeof(F) == 8 ) {
    return F(rng::__impl::unit_f64(rng::__impl::next64(g)));
  } else {
    const u32 r = rng::__impl::next32(g);
    return F(static_cast<float>(r >> 8) * 0x1.0p-24f);
  }
}

template<ieee754_floating F, rng_concept Rng>
[[nodiscard, gnu::always_inline]] inline F
uniform_real(Rng &g, F lo, F hi) noexcept
{
  return lo + (hi - lo) * uniform_real<F>(g);
}

// (0, 1), for inverse transforms which cannot accept either endpoint.  Odd
// mantissas avoid a retry branch and remain exactly representable.
template<ieee754_floating F = f64, rng_concept Rng>
[[nodiscard, gnu::always_inline]] inline F
uniform_open_real(Rng &g) noexcept
{
  if constexpr ( sizeof(F) == 8 ) {
    return F(rng::__impl::open_unit_f64(rng::__impl::next64(g)));
  } else {
    const u32 odd = (rng::__impl::next32(g) >> 8) | 1u;
    return F(f32(odd) * 0x1.0p-24f);
  }
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// uniform_int via Lemire
namespace __impl
{

template<typename U> using __word = micron::conditional_t<(sizeof(U) <= 4), u32, u64>;

template<typename U>
[[nodiscard, gnu::always_inline]] inline constexpr __word<U>
__threshold(U range) noexcept
{
  using W = __word<U>;
  return W((W(0) - W(range)) % range);
}

template<bool Cached, typename U, rng_concept Rng>
[[nodiscard, gnu::always_inline]] inline U
__bounded(Rng &g, U range, __word<U> threshold = 0) noexcept
{
  using W = __word<U>;
  const auto product = [&]() {
    if constexpr ( sizeof(U) <= 4 )
      return u64(rng::__impl::next32(g)) * u64(range);
    else
      return u128(rng::__impl::next64(g)) * u128(range);
  };
  auto m = product();
  // NOTE: defer division for a single draw until rejection is possible
  if ( Cached || W(m) < range ) {
    if constexpr ( !Cached ) threshold = __threshold(range);
    while ( W(m) < threshold ) m = product();
  }
  return U(m >> (8 * sizeof(W)));
}

};

template<typename U, rng_concept Rng>
  requires(micron::is_unsigned_v<U> && micron::is_integral_v<U>)
[[nodiscard, gnu::always_inline]] inline U
uniform_uint_below(Rng &g, U range) noexcept
{
  if ( range == 0 ) return 0;
  return __impl::__bounded<false>(g, range);
}

template<typename T, rng_concept Rng>
  requires(micron::is_integral_v<T>)
[[nodiscard, gnu::always_inline]] inline T
uniform_int(Rng &g, T lo, T hi) noexcept
{
  if ( hi <= lo ) return lo;
  using U = micron::make_unsigned_t<T>;
  const U span = U(hi) - U(lo);
  if ( span == U(~U(0)) ) {
    if constexpr ( sizeof(U) <= 4 )
      return T(U(rng::__impl::next32(g)));
    else
      return T(U(rng::__impl::next64(g)));
  }
  const U range = span + U(1);
  return T(U(lo) + uniform_uint_below<U>(g, range));
}

// %%%%%%%%%%%%%%%%%%%%%%%
// bernoulli
template<rng_concept Rng>
[[nodiscard, gnu::always_inline]] inline bool
bernoulli(Rng &g, f64 p = 0.5) noexcept
{
  if ( p <= 0.0 ) return false;
  if ( p >= 1.0 ) return true;
  if ( p == 0.5 ) return (rng::__impl::next32(g) >> 31) != 0;
  return uniform_real<f64>(g) < p;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// normal via 256-layer Ziggurat

template<ieee754_floating F = f64, rng_concept Rng>
[[nodiscard]] inline F
normal(Rng &g, F mu = F(0), F sigma = F(1)) noexcept
{
  return normal_ziggurat<F>(g, mu, sigma);
}

// %%%%%%%%%%%%%%%%%%%%%
// exp_dist
template<ieee754_floating F = f64, rng_concept Rng>
[[nodiscard, gnu::always_inline]] inline F
exp_dist(Rng &g, F lambda = F(1)) noexcept
{
  // domain guard
  if ( lambda <= F(0) ) return math::ieee::inf_v<F>(0);
  return -math::flog(uniform_open_real<F>(g)) / lambda;
}

// %%%%%%%%%%%%%%%
// poisson
template<typename I = i64, rng_concept Rng>
[[nodiscard]] inline I
poisson(Rng &g, f64 lambda) noexcept
{
  const __impl::__poisson_cache cache(lambda);
  return __impl::__poisson_cached<I>(g, cache);
}

};      // namespace dist
};      // namespace rng
};      // namespace math
};      // namespace micron
