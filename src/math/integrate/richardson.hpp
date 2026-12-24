//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// Richardson extrapolation tbl

#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../bits/impl.hpp"
#include "../ieee.hpp"
#include "../mk.hpp"

namespace micron
{
namespace math
{
namespace integrate
{
namespace richardson
{

template<ieee754_floating F, typename Fn>
[[nodiscard]] inline F
extrapolate(Fn step, F h0, F ratio, usize order, usize max_levels, F tol, usize *n_levels_out, bool &converged) noexcept
{
  converged = false;
  constexpr usize cap = 16;
  if ( max_levels > cap ) max_levels = cap;
  F previous[cap]{};
  F current[cap]{};

  F factor = F(1), base = ratio;
  for ( usize power = order; power; power >>= 1 ) {
    if ( power & 1 ) factor *= base;
    if ( power > 1 ) base *= base;
  }
  F h = h0;
  previous[0] = step(h);
  F best = previous[0];

  for ( usize i = 1; i < max_levels; ++i ) {
    h = h / ratio;
    current[0] = step(h);
    F denom_pow = factor;
    for ( usize j = 1; j <= i; ++j ) {
      current[j] = current[j - 1] + (current[j - 1] - previous[j - 1]) / (denom_pow - F(1));
      denom_pow *= factor;
    }
    const F prev = best;
    best = current[i];
    if ( i >= 2 && mk::manip::fabs<F>(best - prev) < tol ) {
      converged = true;
      if ( n_levels_out ) *n_levels_out = i + 1;
      return best;
    }
    for ( usize j = 0; j <= i; ++j ) previous[j] = current[j];
  }
  if ( n_levels_out ) *n_levels_out = max_levels;
  return best;
}

template<ieee754_floating F, typename Fn>
[[nodiscard]] inline F
extrapolate(Fn step, F h0, F ratio, usize order, usize max_levels, F tol, usize *n_levels_out = nullptr) noexcept
{
  bool converged;
  return extrapolate<F, Fn &>(step, h0, ratio, order, max_levels, tol, n_levels_out, converged);
}

};      // namespace richardson
};      // namespace integrate
};      // namespace math
};      // namespace micron
