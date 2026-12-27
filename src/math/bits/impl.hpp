//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../ieee.hpp"
#if defined(__micron_arch_wasm_any)
#include "../../bits/wasm/math/real.hpp"
#endif

#if defined(__micron_arch_arm32)
#include "../__asm/hw.hpp"
#endif

namespace micron
{
namespace math
{

template<ieee754_floating F, usize Dg> struct poly_coeffs {
  static constexpr usize size = Dg + 1;
  static constexpr usize degree = Dg;
  using value_type = F;
  F data[size];

  [[nodiscard, gnu::always_inline]] constexpr const F &
  operator[](usize i) const noexcept
  {
    return data[i];
  }

  [[nodiscard, gnu::always_inline]] constexpr F &
  operator[](usize i) noexcept
  {
    return data[i];
  }

  [[nodiscard, gnu::always_inline]] constexpr const F *
  begin() const noexcept
  {
    return data;
  }

  [[nodiscard, gnu::always_inline]] constexpr const F *
  end() const noexcept
  {
    return data + size;
  }
};

template<ieee754_floating F, usize N>
inline constexpr usize vec_align_v = (N * sizeof(F) <= 16)   ? 16
                                     : (N * sizeof(F) <= 32) ? 32
                                     : (N * sizeof(F) <= 64) ? 64
                                                             : 128;

template<typename F, usize R, usize C>
inline constexpr usize mat_align_v = (R * C * sizeof(F) <= 16)   ? 16
                                     : (R * C * sizeof(F) <= 32) ? 32
                                                                 : 64;

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
fma(F a, F b, F c) noexcept
{
  if consteval {
#if defined(__micron_arch_wasm_any)
    return micron::wasm::math::fma(a, b, c);
#elif defined(__micron_compiler_clang)
    return F(a * b + c);
#endif
  }
#if defined(__micron_arch_arm32)
  // VFPv3 uses its native non-fused VMLA; VFPv4 keeps fused VFMA semantics
  return hw::fmadd<F>(a, b, c);
#else
  // __builtins are ok, compiler splices in place
  if constexpr ( sizeof(F) == sizeof(float) )
    return F(__builtin_fmaf(float(a), float(b), float(c)));
  else if constexpr ( sizeof(F) == sizeof(double) )
    return F(__builtin_fma(double(a), double(b), double(c)));
#if defined(__micron_no_long_double)
  static_assert(sizeof(F) <= sizeof(double), "wide fma requires long double support");
#else
  else
    return F(__builtin_fmal(static_cast<long double>(a), static_cast<long double>(b), static_cast<long double>(c)));
#endif
#endif
}

template<ieee754_floating F, usize N>
[[nodiscard, gnu::always_inline]] inline constexpr F
horner(const poly_coeffs<F, N> &c, F x) noexcept
{
  const F *__restrict__ const p = c.data;
  F r = p[N];
  for ( usize i = N; i-- > 0; ) r = fma<F>(r, x, p[i]);
  return r;
}

template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
horner_p(const F *__restrict__ c, usize n, F x) noexcept
{
  F r = c[n];
  while ( n-- != 0 ) r = fma<F>(r, x, c[n]);
  return r;
}

// 2-chain split Horner for even degree polynomials in s = x**2
// p(s) = (c0 + c2*s + c4*s**2 + ...) + s*(c1 + c3*s + c5*s**2 + ..)
template<ieee754_floating F>
[[nodiscard, gnu::always_inline]] inline constexpr F
horner_split2(const F *__restrict__ even, usize ne, const F *__restrict__ odd, usize no, F s) noexcept
{
  // p0/p1 will run in parallel
  F pe = even[ne];
  F po = odd[no];
  for ( usize i = ne; i-- > 0; ) pe = fma<F>(pe, s, even[i]);
  for ( usize i = no; i-- > 0; ) po = fma<F>(po, s, odd[i]);
  return fma<F>(po, s, pe);
}

};      // namespace math
};      // namespace micron
