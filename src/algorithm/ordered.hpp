//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"
#include "../memory/actions.hpp"
#include "../tuple.hpp"
#include "../types.hpp"

namespace micron
{
namespace __impl
{

struct __algo_less {
  constexpr bool
  operator()(const auto &a, const auto &b) const
  {
    return a < b;
  }
};

template<typename T>
constexpr decltype(auto)
__algo_transfer(T &x)
{
  if constexpr ( micron::is_move_constructible_v<T> && micron::is_move_assignable_v<T> )
    return micron::move(x);
  else
    return (x);
}

template<typename I>
constexpr void
__algo_swap(I a, I b)
{
  auto tmp = __algo_transfer(*a);
  *a = __algo_transfer(*b);
  *b = __algo_transfer(tmp);
}

template<typename I>
constexpr void
__reverse_range(I first, I end)
{
  while ( first != end && first != --end ) {
    __algo_swap(first, end);
    ++first;
  }
}

}      // namespace __impl

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// Partitioned and sorted random-access ranges. Bounds return insertion positions, including end.

// In-place partition for bidirectional iterators. Neither side is stable.
template<typename I, typename Pred>
constexpr I
partition(I first, I end, Pred pred)
{
  while ( first != end ) {
    if ( pred(*first) ) {
      ++first;
      continue;
    }
    do {
      if ( first == --end ) return first;
    } while ( !pred(*end) );
    __impl::__algo_swap(first, end);
    ++first;
  }
  return first;
}

// Stable split into two separate output ranges.
template<typename I, typename O1, typename O2, typename Pred>
constexpr micron::pair<O1, O2>
partition_copy(I first, I end, O1 yes, O2 no, Pred pred)
{
  for ( ; first != end; ++first ) {
    if ( pred(*first) )
      *yes++ = *first;
    else
      *no++ = *first;
  }
  return { yes, no };
}

template<typename I, typename Pred>
constexpr I
partition_point(I first, I end, Pred pred)
{
  auto n = end - first;
  while ( n > 0 ) {
    const auto half = n / 2;
    I mid = first + half;
    if ( pred(*mid) ) {
      first = mid + 1;
      n -= half + 1;
    } else {
      n = half;
    }
  }
  return first;
}

template<typename I, typename Pred>
constexpr bool
is_partitioned(I first, I end, Pred pred)
{
  while ( first != end && pred(*first) ) ++first;
  if ( first != end )
    while ( ++first != end )
      if ( pred(*first) ) return false;
  return true;
}

template<typename I, typename T, typename Cmp = __impl::__algo_less>
constexpr I
lower_bound(I first, I end, const T &key, Cmp comp = {})
{
  return micron::partition_point(first, end, [&](const auto &x) { return comp(x, key); });
}

template<typename I, typename T, typename Cmp = __impl::__algo_less>
constexpr I
upper_bound(I first, I end, const T &key, Cmp comp = {})
{
  return micron::partition_point(first, end, [&](const auto &x) { return !comp(key, x); });
}

template<typename I, typename T, typename Cmp = __impl::__algo_less>
constexpr bool
binary_search(I first, I end, const T &key, Cmp comp = {})
{
  const auto pos = micron::lower_bound(first, end, key, comp);
  return pos != end && !comp(key, *pos);
}

template<typename I, typename T, typename Cmp = __impl::__algo_less>
constexpr micron::pair<I, I>
equal_range(I first, I end, const T &key, Cmp comp = {})
{
  const auto lo = micron::lower_bound(first, end, key, comp);
  if ( lo == end || comp(key, *lo) ) return { lo, lo };
  return { lo, micron::upper_bound(lo + 1, end, key, comp) };
}

template<typename C, typename Pred>
  requires is_iterable_container<micron::remove_cv_t<C>>
constexpr auto
partition_point(C &c, Pred pred)
{
  return micron::partition_point(c.begin(), c.end(), pred);
}

template<is_iterable_container C, typename Pred>
constexpr bool
is_partitioned(const C &c, Pred pred)
{
  return micron::is_partitioned(c.begin(), c.end(), pred);
}

template<typename C, typename T, typename Cmp = __impl::__algo_less>
  requires is_iterable_container<micron::remove_cv_t<C>>
constexpr auto
lower_bound(C &c, const T &key, Cmp comp = {})
{
  return micron::lower_bound(c.begin(), c.end(), key, comp);
}

template<typename C, typename T, typename Cmp = __impl::__algo_less>
  requires is_iterable_container<micron::remove_cv_t<C>>
constexpr auto
upper_bound(C &c, const T &key, Cmp comp = {})
{
  return micron::upper_bound(c.begin(), c.end(), key, comp);
}

template<is_iterable_container C, typename T, typename Cmp = __impl::__algo_less>
constexpr bool
binary_search(const C &c, const T &key, Cmp comp = {})
{
  return micron::binary_search(c.begin(), c.end(), key, comp);
}

template<typename C, typename T, typename Cmp = __impl::__algo_less>
  requires is_iterable_container<micron::remove_cv_t<C>>
constexpr auto
equal_range(C &c, const T &key, Cmp comp = {})
{
  return micron::equal_range(c.begin(), c.end(), key, comp);
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// Sorted multisets. Equivalent records from the left input precede those from the right.

template<typename I, typename J, typename Cmp = __impl::__algo_less>
constexpr bool
includes(I a, I ae, J b, J be, Cmp comp = {})
{
  while ( b != be ) {
    if ( a == ae || comp(*b, *a) ) return false;
    if ( !comp(*a, *b) ) ++b;
    ++a;
  }
  return true;
}

template<typename I, typename J, typename O, typename Cmp = __impl::__algo_less>
constexpr O
set_union(I a, I ae, J b, J be, O out, Cmp comp = {})
{
  while ( a != ae && b != be ) {
    if ( comp(*b, *a) ) {
      *out++ = *b++;
    } else {
      if ( !comp(*a, *b) ) ++b;
      *out++ = *a++;
    }
  }
  while ( a != ae ) *out++ = *a++;
  while ( b != be ) *out++ = *b++;
  return out;
}

template<typename I, typename J, typename O, typename Cmp = __impl::__algo_less>
constexpr O
set_intersection(I a, I ae, J b, J be, O out, Cmp comp = {})
{
  while ( a != ae && b != be ) {
    if ( comp(*a, *b) ) {
      ++a;
    } else {
      if ( !comp(*b, *a) ) *out++ = *a++;
      ++b;
    }
  }
  return out;
}

template<typename I, typename J, typename O, typename Cmp = __impl::__algo_less>
constexpr O
set_difference(I a, I ae, J b, J be, O out, Cmp comp = {})
{
  while ( a != ae && b != be ) {
    if ( comp(*a, *b) ) {
      *out++ = *a++;
    } else {
      if ( !comp(*b, *a) ) ++a;
      ++b;
    }
  }
  while ( a != ae ) *out++ = *a++;
  return out;
}

template<typename I, typename J, typename O, typename Cmp = __impl::__algo_less>
constexpr O
set_symmetric_difference(I a, I ae, J b, J be, O out, Cmp comp = {})
{
  while ( a != ae && b != be ) {
    if ( comp(*a, *b) ) {
      *out++ = *a++;
    } else if ( comp(*b, *a) ) {
      *out++ = *b++;
    } else {
      ++a;
      ++b;
    }
  }
  while ( a != ae ) *out++ = *a++;
  while ( b != be ) *out++ = *b++;
  return out;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// Lexicographic order and bidirectional permutations

template<typename I, typename J, typename Cmp = __impl::__algo_less>
constexpr bool
lexicographical_compare(I a, I ae, J b, J be, Cmp comp = {})
{
  for ( ; a != ae && b != be; ++a, ++b ) {
    if ( comp(*a, *b) ) return true;
    if ( comp(*b, *a) ) return false;
  }
  return a == ae && b != be;
}

template<typename I, typename Cmp = __impl::__algo_less>
constexpr bool
next_permutation(I first, I end, Cmp comp = {})
{
  if ( first == end ) return false;
  I pivot = end;
  --pivot;
  while ( pivot != first ) {
    const I tail = pivot;
    if ( comp(*--pivot, *tail) ) {
      I successor = end;
      while ( !comp(*pivot, *--successor) ) {
      }
      __impl::__algo_swap(pivot, successor);
      __impl::__reverse_range(tail, end);
      return true;
    }
  }
  __impl::__reverse_range(first, end);
  return false;
}

template<typename I, typename Cmp = __impl::__algo_less>
constexpr bool
prev_permutation(I first, I end, Cmp comp = {})
{
  return micron::next_permutation(first, end, [&](const auto &a, const auto &b) { return comp(b, a); });
}

template<is_iterable_container C, typename Cmp = __impl::__algo_less>
constexpr bool
next_permutation(C &c, Cmp comp = {})
{
  return micron::next_permutation(c.begin(), c.end(), comp);
}

template<is_iterable_container C, typename Cmp = __impl::__algo_less>
constexpr bool
prev_permutation(C &c, Cmp comp = {})
{
  return micron::prev_permutation(c.begin(), c.end(), comp);
}

}      // namespace micron
