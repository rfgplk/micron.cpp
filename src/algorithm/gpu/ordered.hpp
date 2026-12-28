//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../parallel/gpu/ordered.hpp"
#include "../../parallel/gpu/permutation.hpp"
#include "../../parallel/gpu/sets.hpp"
#include "workspace.hpp"

namespace micron::gpu
{
template<__par::__sets::operation Op, element T, usize W, __input<T> A, __input<T> B, __output<T> O>
[[nodiscard]] i32
__set(workspace<T, W> &ws, const A &a, const B &b, O &out, usize &count) noexcept
{
  if ( !__par::__sets::fits<T>(a.size(), b.size()) ) return cl::invalid_value;
  const usize n = __par::__sets::capacity<Op>(a.size(), b.size());
  if ( n > out.size() || (n && !out.begin()) ) return cl::invalid_value;
  if ( i32 e = ws.reserve(ws.z, n) ) return e;
  return ws.template __pair<false>(a, b, [&](auto &x, auto &y) {
    if ( i32 e = __par::__sets::run<Op>(ws.work, x, y, ws.z, a.size(), b.size(), count) ) return e;
    return ws.download(ws.z, out, count);
  });
}

#define MC_HOST_SET(name, op)                                                                                                              \
  template<element T, usize W, __input<T> A, __input<T> B, __output<T> O>                                                                  \
  [[nodiscard]] i32 name(workspace<T, W> &ws, const A &a, const B &b, O &out, usize &count) noexcept                                       \
  {                                                                                                                                        \
    return __set<__par::__sets::operation::op>(ws, a, b, out, count);                                                                      \
  }
MC_HOST_SET(set_union, unite)
MC_HOST_SET(set_intersection, intersect)
MC_HOST_SET(set_difference, difference)
MC_HOST_SET(set_symmetric_difference, symmetric)
#undef MC_HOST_SET

template<element T, usize W, __input<T> A, __input<T> B>
[[nodiscard]] i32
includes(workspace<T, W> &ws, const A &a, const B &b, bool &result) noexcept
{
  return ws.template __pair<false>(a, b, [&](auto &x, auto &y) { return __par::includes(ws.work, x, y, a.size(), b.size(), result); });
}

template<element T, usize W, __input<T> A, __input<T> B>
[[nodiscard]] i32
lexicographical_compare(workspace<T, W> &ws, const A &a, const B &b, bool &result) noexcept
{
  return ws.template __pair<false>(
      a, b, [&](auto &x, auto &y) { return __par::lexicographical_compare(ws.work, x, y, a.size(), b.size(), result); });
}

template<predicate P, element T, usize W, __output<T> C>
[[nodiscard]] i32
partition(workspace<T, W> &ws, C &in, __type_identity_t<T> value, usize &count) noexcept
{
  return ws.__map(in, in, [&](auto &p, auto &x, auto &y, usize n) { return __par::partition<P>(p, x, y, n, value, count); });
}

template<predicate P, element T, usize W, __input<T> C>
[[nodiscard]] i32
partition_point(workspace<T, W> &ws, const C &in, __type_identity_t<T> value, usize &point) noexcept
{
  __uploads pending;
  if ( i32 e = ws.__upload(ws.x, in, pending.first) ) return e;
  return __par::partition_point<P>(ws.work, ws.x, in.size(), value, point);
}

template<predicate P, element T, usize W, __input<T> C>
[[nodiscard]] i32
is_partitioned(workspace<T, W> &ws, const C &in, __type_identity_t<T> value, bool &result) noexcept
{
  __uploads pending;
  if ( i32 e = ws.__upload(ws.x, in, pending.first) ) return e;
  return __par::is_partitioned<P>(ws.work, ws.x, in.size(), value, result);
}

template<element T, usize W, __output<T> C>
[[nodiscard]] i32
next_permutation(workspace<T, W> &ws, C &values, bool &advanced) noexcept
{
  if ( !values.size() ) advanced = false;
  return ws.__apply(values, [&](auto &p, auto &x, usize n) { return __par::next_permutation(p, x, n, advanced); });
}

template<element T, usize W, __output<T> C>
[[nodiscard]] i32
prev_permutation(workspace<T, W> &ws, C &values, bool &advanced) noexcept
{
  if ( !values.size() ) advanced = false;
  return ws.__apply(values, [&](auto &p, auto &x, usize n) { return __par::prev_permutation(p, x, n, advanced); });
}
}      // namespace micron::gpu
