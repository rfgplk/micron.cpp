//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"
#include "../math/constants.hpp"
#include "../math/generic.hpp"
#include "../math/trig.hpp"
#include "../memory/actions.hpp"
#include "../memory/memory.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

#include "../sort/heap.hpp"
#include "ordered.hpp"

namespace micron
{

template<is_iterable_container T>
  requires is_iterable_container<typename T::value_type>
T
melt(const T &obj)
{
  T out;
  using Row = typename T::value_type;
  usize columns = 0;
  usize total = 0;
  for ( const auto &row : obj ) {
    if ( row.size() > columns ) columns = row.size();
    total += row.size();
  }
  if constexpr ( requires { out.reserve(total); } ) out.reserve(total);
  for ( usize i = 0; i < columns; ++i ) {
    for ( usize j = 0; j < obj.size(); ++j ) {
      if ( i >= obj[j].size() ) continue;
      Row r(2);
      r[0] = obj[j][i];
      r[1] = static_cast<typename Row::value_type>(j);
      out.push_back(__impl::__algo_transfer(r));
    }
  }
  return out;
}

template<is_iterable_container T>
  requires micron::is_arithmetic_v<typename T::value_type>
T
cut(const T &obj, const T &bins)
{
  T out;
  out.resize(obj.size());
  // The first edge is the lower endpoint. Equality belongs to the lower bin.
  const auto edges = bins.size() ? bins.begin() + 1 : bins.begin();
  for ( usize i = 0; i < obj.size(); ++i )
    out[i] = static_cast<typename T::value_type>(micron::lower_bound(edges, bins.end(), obj[i]) - edges);
  return out;
}

template<typename I, typename J, typename O>
constexpr O
merge(I first1, I last1, J first2, J last2, O d_first)
{
  while ( first1 != last1 && first2 != last2 ) {
    if ( *first2 < *first1 ) {
      *d_first++ = *first2++;
    } else {
      *d_first++ = *first1++;
    }
  }
  while ( first1 != last1 ) *d_first++ = *first1++;
  while ( first2 != last2 ) *d_first++ = *first2++;
  return d_first;
}

template<is_iterable_container T>
T
merge(const T &obj1, const T &obj2)
{
  T out = obj1;
  out.insert(out.end(), obj2.begin(), obj2.end());
  return out;
}

template<is_iterable_container T>
T
concat(const T &obj1, const T &obj2)
{
  return merge(obj1, obj2);
}

template<typename I>
constexpr void
reverse(I first, I last)
{
  __impl::__reverse_range(first, last);
}

template<typename I>
constexpr I
rotate(I first, I n_first, I last)
{
  if ( first == n_first ) return last;
  if ( n_first == last ) return first;
  __impl::__reverse_range(first, n_first);
  __impl::__reverse_range(n_first, last);
  __impl::__reverse_range(first, last);
  return first + (last - n_first);
}

template<typename I>
I
cycle_rotate(I first, I n_first, I last)
{
  if ( first == n_first ) return last;
  if ( n_first == last ) return first;

  using diff_t = ptrdiff_t;
  diff_t n = last - first;
  diff_t k = n_first - first;
  diff_t g = math::gcd(n, k);

  for ( diff_t i = 0; i < g; ++i ) {
    auto tmp = __impl::__algo_transfer(*(first + i));
    diff_t j = i;

    while ( true ) {
      const diff_t m = j >= n - k ? j - (n - k) : j + k;
      if ( m == i ) break;
      *(first + j) = __impl::__algo_transfer(*(first + m));
      j = m;
    }

    *(first + j) = __impl::__algo_transfer(tmp);
  }

  return first + (last - n_first);
}

template<typename T, typename Cmp>
constexpr void
__sift_down(T *first, umax_t start, umax_t end, Cmp comp)
{
  if ( start >= end / 2 ) return;
  auto value = __impl::__algo_transfer(first[start]);
  while ( start < end / 2 ) {
    umax_t child = 2 * start + 1;
    if ( child + 1 < end && comp(first[child], first[child + 1]) ) ++child;
    if ( !comp(value, first[child]) ) break;
    first[start] = __impl::__algo_transfer(first[child]);
    start = child;
  }
  first[start] = __impl::__algo_transfer(value);
}

template<typename T, typename Cmp>
constexpr void
__sift_up(T *first, umax_t idx, Cmp comp) noexcept
{
  auto value = __impl::__algo_transfer(first[idx]);
  while ( idx > 0 ) {
    const umax_t parent = (idx - 1) >> 1;
    if ( !comp(first[parent], value) ) break;
    first[idx] = __impl::__algo_transfer(first[parent]);
    idx = parent;
  }
  first[idx] = __impl::__algo_transfer(value);
}

namespace __impl
{
template<typename C, typename Cmp>
constexpr void
__make_heap_prefix(C &c, umax_t lim, Cmp comp) noexcept
{
  if ( lim > c.size() ) lim = c.size();
  if ( lim < 2 ) return;

  for ( umax_t i = (lim >> 1); i > 0; ) {
    --i;
    __sift_down(c.begin(), i, lim, comp);
  }
}

template<typename C, typename Cmp>
constexpr void
__push_heap_prefix(C &c, umax_t lim, Cmp comp) noexcept
{
  if ( lim > c.size() ) lim = c.size();
  if ( lim < 2 ) return;

  __sift_up(c.begin(), lim - 1, comp);
}

template<typename C, typename Cmp>
constexpr void
__pop_heap_prefix(C &c, umax_t lim, Cmp comp) noexcept
{
  if ( lim > c.size() ) lim = c.size();
  if ( lim < 2 ) return;

  auto *first = c.begin();

  __impl::__algo_swap(first, first + lim - 1);

  __sift_down(first, 0, lim - 1, comp);
}

}      // namespace __impl

template<is_iterable_container C, typename Cmp>
  requires(!micron::is_integral_v<Cmp>)
constexpr void
make_heap(C &c, Cmp comp) noexcept
{
  __impl::__make_heap_prefix(c, c.size(), comp);
}

template<is_iterable_container C>
constexpr void
make_heap(C &c) noexcept
{
  __impl::__make_heap_prefix(c, c.size(), __impl::__algo_less{});
}

template<is_iterable_container C, typename Cmp>
constexpr void
make_heap(C &c, typename C::umax_type lim, Cmp comp) noexcept
{
  __impl::__make_heap_prefix(c, lim, comp);
}

template<is_iterable_container C>
constexpr void
make_heap(C &c, typename C::umax_type lim) noexcept
{
  __impl::__make_heap_prefix(c, lim, __impl::__algo_less{});
}

template<is_iterable_container C, typename Cmp>
  requires(!requires { typename C::umax_type; })
constexpr void
make_heap(C &c, typename C::size_type lim, Cmp comp) noexcept
{
  __impl::__make_heap_prefix(c, lim, comp);
}

template<is_iterable_container C>
  requires(!requires { typename C::umax_type; })
constexpr void
make_heap(C &c, typename C::size_type lim) noexcept
{
  __impl::__make_heap_prefix(c, lim, __impl::__algo_less{});
}

template<is_iterable_container C, typename Cmp>
  requires(!micron::is_integral_v<Cmp>)
constexpr void
push_heap(C &c, Cmp comp) noexcept
{
  __impl::__push_heap_prefix(c, c.size(), comp);
}

template<is_iterable_container C>
constexpr void
push_heap(C &c) noexcept
{
  __impl::__push_heap_prefix(c, c.size(), __impl::__algo_less{});
}

template<is_iterable_container C, typename Cmp>
constexpr void
push_heap(C &c, typename C::umax_type lim, Cmp comp) noexcept
{
  __impl::__push_heap_prefix(c, lim, comp);
}

template<is_iterable_container C>
constexpr void
push_heap(C &c, typename C::umax_type lim) noexcept
{
  __impl::__push_heap_prefix(c, lim, __impl::__algo_less{});
}

template<is_iterable_container C, typename Cmp>
  requires(!requires { typename C::umax_type; })
constexpr void
push_heap(C &c, typename C::size_type lim, Cmp comp) noexcept
{
  __impl::__push_heap_prefix(c, lim, comp);
}

template<is_iterable_container C>
  requires(!requires { typename C::umax_type; })
constexpr void
push_heap(C &c, typename C::size_type lim) noexcept
{
  __impl::__push_heap_prefix(c, lim, __impl::__algo_less{});
}

template<is_iterable_container C, typename Cmp>
  requires(!micron::is_integral_v<Cmp>)
constexpr void
pop_heap(C &c, Cmp comp) noexcept
{
  __impl::__pop_heap_prefix(c, c.size(), comp);
}

template<is_iterable_container C>
constexpr void
pop_heap(C &c) noexcept
{
  __impl::__pop_heap_prefix(c, c.size(), __impl::__algo_less{});
}

template<is_iterable_container C, typename Cmp>
constexpr void
pop_heap(C &c, typename C::umax_type lim, Cmp comp) noexcept
{
  __impl::__pop_heap_prefix(c, lim, comp);
}

template<is_iterable_container C>
constexpr void
pop_heap(C &c, typename C::umax_type lim) noexcept
{
  __impl::__pop_heap_prefix(c, lim, __impl::__algo_less{});
}

template<is_iterable_container C, typename Cmp>
  requires(!requires { typename C::umax_type; })
constexpr void
pop_heap(C &c, typename C::size_type lim, Cmp comp) noexcept
{
  __impl::__pop_heap_prefix(c, lim, comp);
}

template<is_iterable_container C>
  requires(!requires { typename C::umax_type; })
constexpr void
pop_heap(C &c, typename C::size_type lim) noexcept
{
  __impl::__pop_heap_prefix(c, lim, __impl::__algo_less{});
}

template<is_iterable_container C>
constexpr void
sort_heap(C &c) noexcept
{
  // Default sort_heap consumes a MAX-heap (built by make_heap default) and
  // produces ASCENDING output. __sift_down with comp = (a < b) maintains
  // the max-heap invariant on the shrinking prefix.
  using T = typename C::value_type;
  auto comp = [](const T &a, const T &b) { return a < b; };
  umax_t n = c.size();
  auto *first = c.begin();

  while ( n > 1 ) {
    __impl::__algo_swap(first, first + n - 1);

    --n;
    __sift_down(first, 0, n, comp);
  }
}

template<is_iterable_container C>
constexpr void
sort_heap_min(C &c) noexcept
{
  using T = typename C::value_type;
  auto comp = [](const T &a, const T &b) { return a > b; };
  umax_t n = c.size();
  auto *first = c.begin();

  while ( n > 1 ) {
    __impl::__algo_swap(first, first + n - 1);

    --n;
    __sift_down(first, 0, n, comp);
  }
}

template<is_iterable_container C, typename Cmp>
constexpr void
sort_heap(C &c, Cmp comp) noexcept
{
  umax_t n = c.size();
  auto *first = c.begin();

  while ( n > 1 ) {
    __impl::__algo_swap(first, first + n - 1);

    --n;
    __sift_down(first, 0, n, comp);
  }
}

template<is_iterable_container C>
constexpr bool
is_heap(const C &c) noexcept
{
  using T = typename C::value_type;
  auto comp = [](const T &a, const T &b) { return a < b; };

  umax_t n = c.size();
  auto *first = c.begin();

  for ( umax_t i = 1; i < n; ++i ) {
    umax_t parent = (i - 1) >> 1;
    if ( comp(first[parent], first[i]) ) return false;
  }

  return true;
}

template<is_iterable_container C, typename Cmp>
constexpr bool
is_heap(const C &c, Cmp comp) noexcept
{
  umax_t n = c.size();
  auto *first = c.begin();

  for ( umax_t i = 1; i < n; ++i ) {
    umax_t parent = (i - 1) >> 1;
    if ( comp(first[parent], first[i]) ) return false;
  }

  return true;
}

}      // namespace micron

// TODO: implement all of this, from pandas

/*
melt(frame[, id_vars, value_vars, var_name, ...])
pivot(data, *, columns[, index, values])
pivot_table(data[, values, index, columns, ...])
crosstab(index, columns[, values, rownames, ...])
cut(x, bins[, right, labels, retbins, ...])
qcut(x, q[, labels, retbins, precision, ...])
merge(left, right[, how, on, left_on, ...])
merge_ordered(left, right[, on, left_on, ...])
merge_asof(left, right[, on, left_on, ...])
concat(objs, *[, axis, join, ignore_index, ...])
get_dummies(data[, prefix, prefix_sep, ...])
from_dummies(data[, sep, default_category])
factorize(values[, sort, use_na_sentinel, ...])
unique(values)
lreshape(data, groups[, dropna])
wide_to_long(df, stubnames, i, j[, sep, suffix])
isna(obj)
isnull(obj)
notna(obj)
notnull(obj)
to_numeric(arg[, errors, downcast, ...])
to_datetime(arg[, errors, dayfirst, ...])
to_timedelta(arg[, unit, errors])
date_range([start, end, periods, freq, tz, ...])
bdate_range([start, end, periods, freq, tz, ...])
period_range([start, end, periods, freq, name])
timedelta_range([start, end, periods, freq, ...])
infer_freq(index)
interval_range([start, end, periods, freq, ...])
col(col_name)
*/
