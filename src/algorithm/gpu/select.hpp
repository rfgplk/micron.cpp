//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../parallel/gpu/select.hpp"
#include "workspace.hpp"

namespace micron::gpu
{
template<__par::__select::mode Mode, element T, usize W, __input<T> C, __output<T> O>
[[nodiscard]] i32
__select_copy(workspace<T, W> &ws, const C &in, O &out, usize k) noexcept
{
  const usize n = in.size();
  if ( n > __par::max_count || k > n || !__has_output(out, k) ) return cl::invalid_value;
  if ( !k ) return 0;
  __uploads pending;
  if ( i32 e = ws.reserve(ws.y, k) ) return e;
  if ( i32 e = ws.__upload(ws.x, in, pending.first) ) return e;
  if ( i32 e = pending.finish(__par::__select::run<Mode>(ws.work, ws.x, ws.y, n, k)) ) return e;
  return ws.download(ws.y, out, k);
}

template<element T, usize W, __input<T> C, __output<T> O>
[[nodiscard]] i32
partial_sort_copy(workspace<T, W> &ws, const C &in, O &out, usize k) noexcept
{
  return __select_copy<__par::__select::mode::smallest>(ws, in, out, k);
}

template<element T, usize W, __input<T> C, __output<T> O>
[[nodiscard]] i32
top_k(workspace<T, W> &ws, const C &in, O &out, usize k) noexcept
{
  return __select_copy<__par::__select::mode::largest>(ws, in, out, k);
}

template<element T, usize W, __output<T> C>
[[nodiscard]] i32
partial_sort(workspace<T, W> &ws, C &values, usize k) noexcept
{
  const usize n = values.size();
  if ( n > __par::max_count || k > n ) return cl::invalid_value;
  if ( !k ) return 0;
  return ws.__apply(values, [&](auto &p, auto &x, usize count) { return __par::partial_sort(p, x, count, k); });
}

template<element T, usize W, __output<T> C>
[[nodiscard]] i32
nth_element(workspace<T, W> &ws, C &values, usize k) noexcept
{
  const usize n = values.size();
  if ( n > __par::max_count || k >= n ) return cl::invalid_value;
  return partial_sort(ws, values, k + 1);
}

template<element T, usize W, __output<T> C>
[[nodiscard]] i32
quickselect(workspace<T, W> &ws, C &values, usize k, T &result) noexcept
{
  const usize n = values.size();
  if ( n > __par::max_count || k >= n || !values.begin() ) return cl::invalid_value;
  auto *data = static_cast<T *>(values.begin());
  if ( __overlap(data, n, result) && &result != data + k ) return cl::copy_overlap;
  if ( i32 e = nth_element(ws, values, k) ) return e;
  result = data[k];
  return 0;
}
}      // namespace micron::gpu
