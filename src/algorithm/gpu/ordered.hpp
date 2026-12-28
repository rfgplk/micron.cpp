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
  if ( __overlap(static_cast<T *>(out.begin()), n, count) ) return cl::copy_overlap;
  if ( i32 e = ws.reserve(ws.z, n) ) return e;
  usize written{};
  auto run = [&](auto &x, auto &y) { return __par::__sets::run<Op>(ws.work, x, y, ws.z, a.size(), b.size(), written); };
  if ( i32 e = ws.template __pair<false>(a, b, run) ) return e;
  if ( i32 e = ws.download(ws.z, out, written) ) return e;
  count = written;
  return 0;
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
  return ws.template __query_pair<false>(
      a, b, result, [&](auto &x, auto &y, auto &out) { return __par::includes(ws.work, x, y, a.size(), b.size(), out); });
}

template<element T, usize W, __input<T> A, __input<T> B>
[[nodiscard]] i32
lexicographical_compare(workspace<T, W> &ws, const A &a, const B &b, bool &result) noexcept
{
  return ws.template __query_pair<false>(
      a, b, result, [&](auto &x, auto &y, auto &out) { return __par::lexicographical_compare(ws.work, x, y, a.size(), b.size(), out); });
}

template<predicate P, element T, usize W, __output<T> C>
[[nodiscard]] i32
partition(workspace<T, W> &ws, C &in, __type_identity_t<T> value, usize &count) noexcept
{
  if ( in.size() > __par::max_count || (in.size() && !in.begin()) ) return cl::invalid_value;
  if ( __overlap(static_cast<T *>(in.begin()), in.size(), count) ) return cl::copy_overlap;
  usize written{};
  auto run = [&](auto &p, auto &x, auto &y, usize n) { return __par::partition<P>(p, x, y, n, value, written); };
  if ( i32 e = ws.__map(in, in, run) ) return e;
  count = written;
  return 0;
}

template<predicate P, element T, usize W, __input<T> C>
[[nodiscard]] i32
partition_point(workspace<T, W> &ws, const C &in, __type_identity_t<T> value, usize &point) noexcept
{
  return ws.__query(in, point, [&](auto &out) { return __par::partition_point<P>(ws.work, ws.x, in.size(), value, out); });
}

template<predicate P, element T, usize W, __input<T> C>
[[nodiscard]] i32
is_partitioned(workspace<T, W> &ws, const C &in, __type_identity_t<T> value, bool &result) noexcept
{
  return ws.__query(in, result, [&](auto &out) { return __par::is_partitioned<P>(ws.work, ws.x, in.size(), value, out); });
}

template<element T, usize W, __output<T> C>
[[nodiscard]] i32
next_permutation(workspace<T, W> &ws, C &values, bool &advanced) noexcept
{
  bool moved{};
  if ( i32 e = ws.__apply(values, [&](auto &p, auto &x, usize n) { return __par::next_permutation(p, x, n, moved); }) ) return e;
  advanced = moved;
  return 0;
}

template<element T, usize W, __output<T> C>
[[nodiscard]] i32
prev_permutation(workspace<T, W> &ws, C &values, bool &advanced) noexcept
{
  bool moved{};
  if ( i32 e = ws.__apply(values, [&](auto &p, auto &x, usize n) { return __par::prev_permutation(p, x, n, moved); }) ) return e;
  advanced = moved;
  return 0;
}
}      // namespace micron::gpu
