//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../parallel/gpu/elementwise.hpp"
#include "../../parallel/gpu/memory.hpp"
#include "../../parallel/gpu/scan.hpp"
#include "../../parallel/gpu/sort.hpp"
#include "numeric.hpp"
#include "ordered.hpp"
#include "select.hpp"

namespace micron::gpu
{
template<fixed_string Expr, element T, usize W, __input<T> C, __output<T> O>
[[nodiscard]] i32
transform(workspace<T, W> &ws, const C &in, O &out, __type_identity_t<T> a = {}, __type_identity_t<T> b = {}) noexcept
{
  return ws.__map(in, out, [&](auto &p, auto &x, auto &y, usize n) { return __par::transform<Expr>(p, x, y, n, a, b); });
}

template<fixed_string Expr, element T, usize W, __input<T> C, __input<T> D, __output<T> O>
[[nodiscard]] i32
transform(workspace<T, W> &ws, const C &in, const D &rhs, O &out, __type_identity_t<T> a = {}, __type_identity_t<T> b = {}) noexcept
{
  const usize n = in.size();
  if ( n > __par::max_count || out.size() < n || (n && !out.begin()) ) return cl::invalid_value;
  if ( i32 e = ws.reserve(ws.z, n) ) return e;
  if ( i32 e = ws.__pair(in, rhs, [&](auto &x, auto &y) { return __par::transform<Expr>(ws.work, x, y, ws.z, n, a, b); }) ) return e;
  return ws.download(ws.z, out, n);
}

template<fixed_string Expr, element T, usize W, __output<T> C>
[[nodiscard]] i32
for_each(workspace<T, W> &ws, C &c, __type_identity_t<T> a = {}, __type_identity_t<T> b = {}) noexcept
{
  return ws.__apply(c, [&](auto &p, auto &x, usize n) { return __par::for_each<Expr>(p, x, n, a, b); });
}

template<fixed_string Expr, element T, usize W, __output<T> C>
[[nodiscard]] i32
generate(workspace<T, W> &ws, C &c, __type_identity_t<T> a = {}, __type_identity_t<T> b = {}) noexcept
{
  return ws.template __apply<false>(c, [&](auto &p, auto &x, usize n) { return __par::generate<Expr>(p, x, n, a, b); });
}

template<element T, usize W, __output<T> C>
[[nodiscard]] i32
fill(workspace<T, W> &ws, C &c, __type_identity_t<T> value) noexcept
{
  return ws.template __apply<false>(c, [&](auto &p, auto &x, usize n) { return __par::fill(p, x, n, value); });
}

template<element T, usize W, __output<T> C>
[[nodiscard]] i32
iota(workspace<T, W> &ws, C &c, __type_identity_t<T> first = {}) noexcept
{
  return ws.template __apply<false>(c, [&](auto &p, auto &x, usize n) { return __par::iota(p, x, n, first); });
}

template<element T, usize W, __output<T> C>
[[nodiscard]] i32
clip(workspace<T, W> &ws, C &c, __type_identity_t<T> lo, __type_identity_t<T> hi) noexcept
{
  return ws.__apply(c, [&](auto &p, auto &x, usize n) { return __par::clip(p, x, n, lo, hi); });
}

#define MICRON_GPU_INPLACE(NAME, VALID)                                                                                                    \
  template<element T, usize W, __output<T> C>                                                                                              \
    requires(VALID)                                                                                                                        \
  [[nodiscard]] i32 NAME(workspace<T, W> &ws, C &c) noexcept                                                                               \
  {                                                                                                                                        \
    return ws.__apply(c, __par::NAME<T, W>);                                                                                               \
  }
MICRON_GPU_INPLACE(absolute, true)
MICRON_GPU_INPLACE(sign, true)
MICRON_GPU_INPLACE(sort, true)
MICRON_GPU_INPLACE(stable, true)
MICRON_GPU_INPLACE(reverse, true)
MICRON_GPU_INPLACE(round, is_floating_point_v<T>)
MICRON_GPU_INPLACE(ceil, is_floating_point_v<T>)
MICRON_GPU_INPLACE(floor, is_floating_point_v<T>)
MICRON_GPU_INPLACE(sin, is_floating_point_v<T>)
MICRON_GPU_INPLACE(cos, is_floating_point_v<T>)
MICRON_GPU_INPLACE(tan, is_floating_point_v<T>)
MICRON_GPU_INPLACE(asin, is_floating_point_v<T>)
MICRON_GPU_INPLACE(acos, is_floating_point_v<T>)
MICRON_GPU_INPLACE(atan, is_floating_point_v<T>)
MICRON_GPU_INPLACE(sinh, is_floating_point_v<T>)
MICRON_GPU_INPLACE(cosh, is_floating_point_v<T>)
MICRON_GPU_INPLACE(tanh, is_floating_point_v<T>)
MICRON_GPU_INPLACE(asinh, is_floating_point_v<T>)
MICRON_GPU_INPLACE(acosh, is_floating_point_v<T>)
MICRON_GPU_INPLACE(atanh, is_floating_point_v<T>)
MICRON_GPU_INPLACE(exp, is_floating_point_v<T>)
MICRON_GPU_INPLACE(log, is_floating_point_v<T>)
MICRON_GPU_INPLACE(log10, is_floating_point_v<T>)
MICRON_GPU_INPLACE(sqrt, is_floating_point_v<T>)
MICRON_GPU_INPLACE(cbrt, is_floating_point_v<T>)
MICRON_GPU_INPLACE(degrees, is_floating_point_v<T>)
MICRON_GPU_INPLACE(radians, is_floating_point_v<T>)
#undef MICRON_GPU_INPLACE

#define MICRON_GPU_ARITH(NAME)                                                                                                             \
  template<element T, usize W, __output<T> C> [[nodiscard]] i32 NAME(workspace<T, W> &ws, C &c, __type_identity_t<T> value) noexcept       \
  {                                                                                                                                        \
    return ws.__apply(c, [&](auto &p, auto &x, usize n) { return __par::NAME(p, x, n, value); });                                          \
  }
MICRON_GPU_ARITH(add)
MICRON_GPU_ARITH(subtract)
MICRON_GPU_ARITH(multiply)
MICRON_GPU_ARITH(divide)
MICRON_GPU_ARITH(pow)
#undef MICRON_GPU_ARITH

#define MICRON_GPU_OFFSET(NAME)                                                                                                            \
  template<element T, usize W, __output<T> C> [[nodiscard]] i32 NAME(workspace<T, W> &ws, C &c, usize k) noexcept                          \
  {                                                                                                                                        \
    return ws.__map(c, c, [&](auto &p, auto &x, auto &y, usize n) { return __par::NAME(p, x, y, n, k); });                                 \
  }
MICRON_GPU_OFFSET(rotate_left)
MICRON_GPU_OFFSET(rotate_right)
MICRON_GPU_OFFSET(shift_left)
MICRON_GPU_OFFSET(shift_right)
#undef MICRON_GPU_OFFSET

template<element T, usize W, __input<T> C, __output<T> O>
[[nodiscard]] i32
reverse_copy(workspace<T, W> &ws, const C &in, O &out) noexcept
{
  return ws.__map(in, out, __par::reverse_copy<T, W>);
}

template<element T, usize W, __input<T> C, __output<T> O>
[[nodiscard]] i32
adjacent_difference(workspace<T, W> &ws, const C &in, O &out) noexcept
{
  return ws.__map(in, out, __par::adjacent_difference<T, W>);
}

#define MICRON_GPU_PREFIX(NAME, EXTRA)                                                                                                     \
  template<element T, usize W, __input<T> C, __output<T> O>                                                                                \
  [[nodiscard]] i32 NAME(workspace<T, W> &ws, const C &in, O &out, __type_identity_t<T> init = {}) noexcept                                \
  {                                                                                                                                        \
    return ws.__map(in, out, [&](auto &p, auto &x, auto &y, usize n) { return __par::NAME(p, x, y, n, init); }, EXTRA);                    \
  }
MICRON_GPU_PREFIX(inclusive_scan, 0)
MICRON_GPU_PREFIX(exclusive_scan, 0)
MICRON_GPU_PREFIX(scanl, 1)
#undef MICRON_GPU_PREFIX

template<element T, usize W, __input<T> C, __output<T> O, class Fn>
[[nodiscard]] i32
__compact(workspace<T, W> &ws, const C &in, O &out, usize &count, Fn fn) noexcept
{
  usize n = in.size();
  if ( n > __par::max_count || out.size() < n || (n && !out.begin()) ) return cl::invalid_value;
  if ( __overlap(static_cast<T *>(out.begin()), n, count) ) return cl::copy_overlap;
  __uploads pending;
  if ( i32 err = ws.__upload(ws.x, in, pending.first) ) return err;
  if ( i32 err = ws.reserve(ws.y, n) ) return pending.finish(err);
  usize written{};
  if ( i32 err = pending.finish(fn(ws.work, ws.x, ws.y, n, written)) ) return err;
  if ( i32 err = ws.download(ws.y, out, written) ) return err;
  count = written;
  return 0;
}

template<predicate P, element T, usize W, __input<T> C, __output<T> O>
[[nodiscard]] i32
filter(workspace<T, W> &ws, const C &in, O &out, __type_identity_t<T> value, usize &count) noexcept
{
  return __compact(ws, in, out, count,
                   [&](auto &p, auto &x, auto &y, usize n, usize &k) { return __par::filter<P>(p, x, y, n, value, k); });
}

template<predicate P, element T, usize W, __input<T> C, __output<T> O>
[[nodiscard]] i32
where(workspace<T, W> &ws, const C &in, O &out, __type_identity_t<T> value, usize &count) noexcept
{
  return filter<P>(ws, in, out, value, count);
}

template<element T, usize W, __input<T> C, __output<T> O>
[[nodiscard]] i32
unique(workspace<T, W> &ws, const C &in, O &out, usize &count) noexcept
{
  return __compact(ws, in, out, count, __par::unique<T, W>);
}

template<element T, usize W, __input<T> C, __input<T> D, __output<T> O>
[[nodiscard]] i32
merge(workspace<T, W> &ws, const C &left, const D &right, O &out) noexcept
{
  if ( left.size() > __par::max_count || right.size() > __par::max_count - left.size() ) return cl::invalid_value;
  const usize n = left.size() + right.size();
  if ( n > __par::max_count || out.size() < n || (n && !out.begin()) ) return cl::invalid_value;
  if ( i32 e = ws.reserve(ws.z, n) ) return e;
  auto combine = [&](auto &x, auto &y) { return __par::merge(ws.work, x, y, ws.z, left.size(), right.size()); };
  if ( i32 e = ws.template __pair<false>(left, right, combine) ) return e;
  return ws.download(ws.z, out, n);
}
}      // namespace micron::gpu
