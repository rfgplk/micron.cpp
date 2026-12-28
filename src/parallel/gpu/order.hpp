//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "engine.hpp"

namespace micron::parallel::gpu
{
namespace __order
{
inline constexpr fixed_string keys(R"(
// NOTE: compare ieee bits to keep subnormals on devices that flush them to zero
#if MC_FLOAT
#if MC_BITS == 32
typedef uint K;
#define INF_BITS 0x7f800000u
#else
typedef ulong K;
#define INF_BITS 0x7ff0000000000000ul
#endif
#define PAD ((K)~(K)0)

inline K order(K x) {
  K sign = (K)1 << (MC_BITS - 1);
  K mag = x & (sign - 1);
  return mag > INF_BITS ? PAD : x & sign ? sign - mag : sign + mag;
}
#else
typedef T K;
#define PAD MC_MAX
inline K order(K x) { return x; }
#endif

// NOTE: break ties in favor of the left run at every merge path intersection
#define SPLIT(name,space)                                                        \
inline uint name(space const K *a, space const K *b, uint na, uint nb, uint d) { \
  uint lo = d > nb ? d - nb : 0, hi = min(d, na);                               \
  while (lo < hi) {                                                             \
    uint m = (lo + hi) >> 1;                                                    \
    if (order(b[d - m - 1]) < order(a[m])) hi = m;                              \
    else lo = m + 1;                                                            \
  }                                                                             \
  return lo;                                                                    \
}
SPLIT(split_tile,local)
SPLIT(split_runs,global)

)");

template<class R>
concept count_result = is_same_v<R, usize> || is_same_v<R, buffer<u32>>;

template<count_result R, element T, usize W>
[[nodiscard]] i32
count(plan<T, W> &p, R &result, const cl::buffer &totals, usize offset) noexcept
{
  if constexpr ( is_same_v<R, buffer<u32>> )
    return p.device().copy(totals, result.storage(), sizeof(u32), offset);
  else {
    u32 value{};
    if ( i32 e = p.device().read(totals, &value, sizeof(u32), offset) ) return e;
    result = value;
    return 0;
  }
}

template<count_result R, element T, usize W>
[[nodiscard]] i32
constant(plan<T, W> &p, R &result, u32 value) noexcept
{
  if constexpr ( is_same_v<R, buffer<u32>> )
    return p.device().fill(result.storage(), value, sizeof(u32));
  else {
    result = value;
    return 0;
  }
}
}      // namespace __order
}      // namespace micron::parallel::gpu
