//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "impl.hpp"
#include "kernels.hpp"

namespace micron::math::splines
{
template<ieee754_floating F> struct nearest_1d;
template<ieee754_floating F> struct cubic_spline_1d;

namespace __impl_splines_bits
{
template<bool Streaming, typename S, ieee754_floating F>
inline void
__sorted_batch(const S &s, const F *__restrict__ xq, F *__restrict__ out, usize count) noexcept
{
  if ( !count ) return;
  const usize n = s.xs.size();
  if ( n < 2 || (Streaming && !is_sorted_nondecreasing(xq, count)) ) {
    for ( usize i = 0; i < count; ++i ) out[i] = evaluate(s, xq[i]);
    return;
  }
  const F *xs = s.xs.data();
  const F last = xs[n - 1];
  usize query = 0;
  while ( query < count && xq[query] <= xs[0] ) {
    out[query] = evaluate(s, xq[query]);
    ++query;
  }
  usize segment = 0;
  if constexpr ( !is_same_v<S, nearest_1d<F>> ) {
    if ( query < count && xq[query] < last ) segment = locate_segment<F>(xs, n, xq[query], segment);
  }
  // TODO: benchmark galloping search for sorted queries that skip many knots
  while ( query < count && xq[query] < last ) {
    // the final knot bounds every interior query
    while ( xq[query] > xs[segment + 1] ) ++segment;
    const usize begin = query;
    const F left = xs[segment], right = xs[segment + 1];
    if constexpr ( is_same_v<S, nearest_1d<F>> ) {
      const F *ys = s.ys.data();
      if ( count - begin < 4 || xq[begin + 3] > right ) {
        out[query] = xq[query] - left < right - xq[query] ? ys[segment] : ys[segment + 1];
        ++query;
        continue;
      }
      query = __spline_arch::sorted_run_end(xq, count, begin, right, last);
      __spline_arch::nearest_batch(left, right, ys[segment], ys[segment + 1], xq + begin, out + begin, query - begin);
    } else {
      const bool single = begin + 1 == count || xq[begin + 1] > right;
      query = single ? begin + 1 : __spline_arch::sorted_run_end(xq, count, begin, right, last);
      if constexpr ( is_same_v<S, cubic_spline_1d<F>> ) {
        const auto &p = s.seg.data()[segment];
        if ( single )
          out[begin] = eval_cubic_local(p, xq[begin] - left);
        else if constexpr ( Streaming )
          __spline_arch::cubic_horner_stream_batch(p, left, xq + begin, out + begin, query - begin);
        else
          __spline_arch::cubic_horner_batch(p, left, xq + begin, out + begin, query - begin);
      } else {
        const F *ys = s.ys.data();
        const F slope = (ys[segment + 1] - ys[segment]) / (right - left);
        if ( single )
          out[begin] = math::fma<F>(slope, xq[begin] - left, ys[segment]);
        else if constexpr ( Streaming )
          __spline_arch::linear_stream_batch(left, ys[segment], slope, xq + begin, out + begin, query - begin);
        else
          __spline_arch::linear_batch(left, ys[segment], slope, xq + begin, out + begin, query - begin);
      }
    }
  }
  while ( query < count ) {
    out[query] = evaluate(s, xq[query]);
    ++query;
  }
  if constexpr ( Streaming ) {
    if ( count * sizeof(F) >= 64 ) __spline_arch::spline_store_fence();
  } else {
    s.last_hit = xq[count - 1] >= last ? n - 2 : segment;
  }
}
};      // namespace __impl_splines_bits
}      // namespace micron::math::splines
