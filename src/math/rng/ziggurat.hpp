//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// NOTE: strip zero covers the base and tail
// NOTE: strip widths increase from the peak at index one to the tail boundary at index 255

#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../bits.hpp"
#include "../bits/exp.hpp"
#include "../bits/log.hpp"
#include "../generic.hpp"
#include "../log.hpp"
#include "../sqrt.hpp"
#include "engines.hpp"

namespace micron
{
namespace math
{
namespace rng
{
namespace dist
{

namespace mkbits
{

struct ziggurat_tables {
  f64 w[256];      // x[i] / 2^53  (region 0: area-based width q/2^53)
  f64 f[256];      // exp(-x[i]^2 / 2)
  u64 k[256];      // NOTE: thresholds scale the previous width by the inverse current width and the draw range

  static constexpr f64 R = 3.6541528853610088;
  static constexpr f64 V = 0.00492867323399;
};

// f(x) = exp(-x^2/2)
[[nodiscard]] consteval f64
__zig_f(f64 x) noexcept
{
  return math::mkbits::exp_ns::exp_f64(-0.5 * x * x);
}

[[nodiscard]] consteval ziggurat_tables
build_ziggurat() noexcept
{
  ziggurat_tables t{};
  constexpr f64 M = 9007199254740992.0;      // 2^53

  const f64 R = ziggurat_tables::R;
  const f64 V = ziggurat_tables::V;
  const f64 fR = __zig_f(R);
  const f64 q = V / fR;      // width of the base rectangle incl. tail mass

  // base strip + tail
  t.k[0] = u64((R / q) * M);
  t.w[0] = q / M;
  t.f[0] = 1.0;

  t.w[255] = R / M;
  t.f[255] = fR;
  t.k[1] = 0;

  // walking the stack downward in index
  f64 dn = R;      // x[255]
  f64 tn = R;      // previous x (for the k ratio)
  bool closed = true;
  for ( int i = 254; i >= 1; --i ) {
    const f64 arg = V / dn + __zig_f(dn);
    if ( !(arg > 0.0 && arg < 1.0) ) closed = false;
    dn = math::fsqrt(-2.0 * math::mkbits::log_ns::log_f64(arg));
    t.k[i + 1] = u64((dn / tn) * M);
    tn = dn;
    t.f[i] = __zig_f(dn);
    t.w[i] = dn / M;
  }

  const f64 smallest = dn;      // x[1]
  const bool sane = closed && smallest > 0.20 && smallest < 0.23 && t.f[1] > 0.97 && t.f[1] < 0.98;
  if ( !sane ) {
    // static_assert(false, "division by zero in build_ziggurat");
    // int *boom = nullptr;
    //(void)*boom;      // actually hard compile err if evaluated, above doesn't work
    // neither did that
    __builtin_unreachable();      // THIS SHOULD
  }
  return t;
}

inline constinit const ziggurat_tables ziggurat = build_ziggurat();

};      // namespace mkbits

namespace __impl
{

// NOTE: keep the slow paths independent of engine state so callers can retain it in registers
[[nodiscard, gnu::noinline]] inline f64
__zig_tail(u64 first, u64 second) noexcept
{
  constexpr f64 R = mkbits::ziggurat_tables::R;
  const f64 x = -math::mkbits::log_ns::log_f64(rng::__impl::open_unit_f64(first)) / R;
  const f64 y = -math::mkbits::log_ns::log_f64(rng::__impl::open_unit_f64(second));
  return y + y < x * x ? 0.0 : R + x;
}

[[nodiscard, gnu::noinline]] inline bool
__zig_accept(usize i, f64 x, u64 word) noexcept
{
  const auto &f = mkbits::ziggurat.f;
  const f64 u = rng::__impl::unit_f64(word);
  return f[i] + u * (f[i - 1] - f[i]) < math::mkbits::exp_ns::exp_f64(-x * x * 0.5);
}

};

template<ieee754_floating F = f64, rng_concept Rng>
[[nodiscard, gnu::always_inline]] inline F
normal_ziggurat(Rng &g, F mu = F(0), F sigma = F(1)) noexcept
{
  for ( ;; ) {
    const u64 word = rng::__impl::next64(g);
    const u64 magnitude = word >> 11;
    const usize i = (word >> 1) & 255;
    const i64 sign = -i64(word & 1);
    const i64 hz = (i64(magnitude) ^ sign) - sign;
    f64 x = f64(hz) * mkbits::ziggurat.w[i];
    if ( magnitude >= mkbits::ziggurat.k[i] ) [[unlikely]] {
      if ( i == 0 ) {
        do {
          const u64 first = rng::__impl::next64(g);
          x = __impl::__zig_tail(first, rng::__impl::next64(g));
        } while ( x == 0.0 );
        if ( sign ) x = -x;
      } else if ( !__impl::__zig_accept(i, x, rng::__impl::next64(g)) )
        continue;
    }
    return F(mu + sigma * F(x));
  }
}

};      // namespace dist
};      // namespace rng
};      // namespace math
};      // namespace micron
