//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../parallel/gpu/numeric.hpp"
#include "workspace.hpp"

namespace micron::gpu
{
using __par::accumulator_t;
using __par::reduction;

template<reduction R, element T, usize W, __input<T> C>
[[nodiscard]] i32
reduce(workspace<T, W> &ws, const C &in, accumulator_t<T> init, accumulator_t<T> &result) noexcept
{
  __uploads pending;
  if ( i32 err = ws.__upload(ws.x, in, pending.first) ) return err;
  return __par::reduce<R>(ws.work, ws.x, in.size(), init, result);
}

template<element T, usize W, __input<T> C>
[[nodiscard]] i32
accumulate(workspace<T, W> &ws, const C &in, accumulator_t<T> init, accumulator_t<T> &result) noexcept
{
  return reduce<reduction::sum>(ws, in, init, result);
}

template<element T, usize W, __input<T> C, __input<T> D>
[[nodiscard]] i32
inner_product(workspace<T, W> &ws, const C &in, const D &rhs, accumulator_t<T> init, accumulator_t<T> &result) noexcept
{
  return ws.__pair(in, rhs, [&](auto &x, auto &y) { return __par::inner_product(ws.work, x, y, in.size(), init, result); });
}

template<element T, usize W, __input<T> C, class R>
  requires is_floating_point_v<R>
[[nodiscard]] i32
mean(workspace<T, W> &ws, const C &in, R &result) noexcept
{
  __uploads pending;
  if ( i32 err = ws.__upload(ws.x, in, pending.first) ) return err;
  return __par::mean(ws.work, ws.x, in.size(), result);
}

#define MICRON_GPU_QUERY(NAME, TYPE, VALID)                                                                                                \
  template<element T, usize W, __input<T> C>                                                                                               \
    requires(VALID)                                                                                                                        \
  [[nodiscard]] i32 NAME(workspace<T, W> &ws, const C &in, TYPE &result) noexcept                                                          \
  {                                                                                                                                        \
    __uploads pending;                                                                                                                     \
    if ( i32 err = ws.__upload(ws.x, in, pending.first) ) return err;                                                                      \
    return __par::NAME(ws.work, ws.x, in.size(), result);                                                                                  \
  }
MICRON_GPU_QUERY(sum, accumulator_t<T>, true)
MICRON_GPU_QUERY(min, T, true)
MICRON_GPU_QUERY(max, T, true)
MICRON_GPU_QUERY(min_at, usize, true)
MICRON_GPU_QUERY(max_at, usize, true)
MICRON_GPU_QUERY(is_sorted, bool, true)
MICRON_GPU_QUERY(adjacent_find, usize, true)
MICRON_GPU_QUERY(geomean, T, is_floating_point_v<T>)
MICRON_GPU_QUERY(harmonicmean, T, is_floating_point_v<T>)
#undef MICRON_GPU_QUERY

#define MICRON_GPU_FIND(NAME, TYPE)                                                                                                        \
  template<element T, usize W, __input<T> C>                                                                                               \
  [[nodiscard]] i32 NAME(workspace<T, W> &ws, const C &in, __type_identity_t<T> value, TYPE &result) noexcept                              \
  {                                                                                                                                        \
    __uploads pending;                                                                                                                     \
    if ( i32 err = ws.__upload(ws.x, in, pending.first) ) return err;                                                                      \
    return __par::NAME(ws.work, ws.x, in.size(), value, result);                                                                           \
  }
MICRON_GPU_FIND(find, usize)
MICRON_GPU_FIND(find_last, usize)
MICRON_GPU_FIND(count, usize)
MICRON_GPU_FIND(contains, bool)
#undef MICRON_GPU_FIND

#define MICRON_GPU_PREDICATE(NAME, TYPE)                                                                                                   \
  template<predicate P, element T, usize W, __input<T> C>                                                                                  \
  [[nodiscard]] i32 NAME(workspace<T, W> &ws, const C &in, __type_identity_t<T> value, TYPE &result) noexcept                              \
  {                                                                                                                                        \
    __uploads pending;                                                                                                                     \
    if ( i32 err = ws.__upload(ws.x, in, pending.first) ) return err;                                                                      \
    return __par::NAME<P>(ws.work, ws.x, in.size(), value, result);                                                                        \
  }
MICRON_GPU_PREDICATE(count_if, usize)
MICRON_GPU_PREDICATE(find_if, usize)
MICRON_GPU_PREDICATE(find_if_not, usize)
MICRON_GPU_PREDICATE(find_last_if, usize)
MICRON_GPU_PREDICATE(find_last_if_not, usize)
MICRON_GPU_PREDICATE(all_of, bool)
MICRON_GPU_PREDICATE(any_of, bool)
MICRON_GPU_PREDICATE(none_of, bool)
#undef MICRON_GPU_PREDICATE

template<element T, usize W, __input<T> C, __input<T> D>
[[nodiscard]] i32
equal(workspace<T, W> &ws, const C &in, const D &rhs, bool &result) noexcept
{
  if ( in.size() != rhs.size() ) {
    result = false;
    return 0;
  }
  return ws.__pair(in, rhs, [&](auto &x, auto &y) { return __par::equal(ws.work, x, y, in.size(), result); });
}

template<element T, usize W, __input<T> C, __input<T> D>
[[nodiscard]] i32
mismatch(workspace<T, W> &ws, const C &in, const D &rhs, usize &result) noexcept
{
  return ws.__pair(in, rhs, [&](auto &x, auto &y) { return __par::mismatch(ws.work, x, y, in.size(), result); });
}

template<element T, usize W, __input<T> C, __input<T> D>
[[nodiscard]] i32
search(workspace<T, W> &ws, const C &in, const D &pattern, usize &result) noexcept
{
  // NOTE: the result may alias an input even when the search needs no kernel
  usize at{};
  if ( i32 e = ws.template __pair<false>(in, pattern,
                                         [&](auto &x, auto &y) { return __par::search(ws.work, x, y, in.size(), pattern.size(), at); }) )
    return e;
  result = at;
  return 0;
}

template<element T, usize W, __input<T> C>
[[nodiscard]] i32
search_n(workspace<T, W> &ws, const C &in, usize length, __type_identity_t<T> value, usize &result) noexcept
{
  usize at{};
  {
    __uploads pending;
    if ( i32 err = ws.__upload(ws.x, in, pending.first) ) return err;
    if ( i32 err = __par::search_n(ws.work, ws.x, in.size(), length, value, at) ) return err;
  }
  result = at;
  return 0;
}
}      // namespace micron::gpu
