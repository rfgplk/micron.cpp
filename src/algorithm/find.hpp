//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"
#include "../math/generic.hpp"
#include "../memory/actions.hpp"
#include "../memory/addr.hpp"
#include "../memory/memory.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

#include "../bits/__visit_kv.hpp"
#include "../tuple.hpp"

#include "__scan.hpp"
#include "ordered.hpp"

namespace micron
{

template<typename T, typename C>
concept __scan_eligible = __impl::lane_scannable<T> and micron::is_same_v<micron::remove_cv_t<T>, micron::remove_cv_t<C>>;

template<typename T, typename C>
  requires(micron::same_as<T, C> or micron::comparable_with<T, C>)
constexpr bool
all_of(const T *first, const T *end, const C &comp) noexcept
{
  if constexpr ( __scan_eligible<T, C> ) {
    const usize n = static_cast<usize>(end - first);
    return __impl::scan_find_not(first, n, static_cast<T>(comp)) == n;
  } else {
    for ( ; first != end; ++first )
      if ( *first != comp ) return false;
    return true;
  }
}

template<class T, typename C>
  requires(micron::same_as<typename T::value_type, C> or micron::comparable_with<typename T::value_type, C>)
constexpr bool
all_of(const T *first, const T *end, const C &comp) noexcept
{
  for ( ; first != end; ++first )
    if ( *first != comp ) return false;
  return true;
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T>
constexpr bool
all_of(const T *first, const T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( !fn(*first) ) return false;
  return true;
}

template<typename T, typename Fn>
  requires(!micron::is_invocable_v<Fn, const T>) && micron::is_invocable_v<Fn, const T *>
constexpr bool
all_of(const T *first, const T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( !fn(first) ) return false;
  return true;
}

template<typename T, typename C>
  requires(micron::same_as<T, C> or micron::comparable_with<T, C>)
constexpr bool
any_of(const T *first, const T *end, const C &comp) noexcept
{
  if constexpr ( __scan_eligible<T, C> ) {
    const usize n = static_cast<usize>(end - first);
    return __impl::scan_find(first, n, static_cast<T>(comp)) != n;
  } else {
    for ( ; first != end; ++first )
      if ( *first == comp ) return true;
    return false;
  }
}

template<class T, typename C>
  requires(micron::same_as<typename T::value_type, C> or micron::comparable_with<typename T::value_type, C>)
constexpr bool
any_of(const T *first, const T *end, const C &comp) noexcept
{
  for ( ; first != end; ++first )
    if ( *first == comp ) return true;
  return false;
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T>
constexpr bool
any_of(const T *first, const T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( fn(*first) ) return true;
  return false;
}

template<typename T, typename Fn>
  requires(!micron::is_invocable_v<Fn, const T>) && micron::is_invocable_v<Fn, const T *>
constexpr bool
any_of(const T *first, const T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( fn(first) ) return true;
  return false;
}

template<typename T, typename C>
  requires(micron::same_as<T, C> or micron::comparable_with<T, C>)
constexpr bool
none_of(const T *first, const T *end, const C &comp) noexcept
{
  if constexpr ( __scan_eligible<T, C> ) {
    const usize n = static_cast<usize>(end - first);
    return __impl::scan_find(first, n, static_cast<T>(comp)) == n;
  } else {
    for ( ; first != end; ++first )
      if ( *first == comp ) return false;
    return true;
  }
}

template<class T, typename C>
  requires(micron::same_as<typename T::value_type, C> or micron::comparable_with<typename T::value_type, C>)
constexpr bool
none_of(const T *first, const T *end, const C &comp) noexcept
{
  for ( ; first != end; ++first )
    if ( *first == comp ) return false;
  return true;
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T>
constexpr bool
none_of(const T *first, const T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( fn(*first) ) return false;
  return true;
}

template<typename T, typename Fn>
  requires(!micron::is_invocable_v<Fn, const T>) && micron::is_invocable_v<Fn, const T *>
constexpr bool
none_of(const T *first, const T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( fn(first) ) return false;
  return true;
}

template<is_iterable_container C, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type>
constexpr bool
all_of(const C &c, Fn fn) noexcept
{
  return all_of(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires(!micron::is_invocable_v<Fn, const typename C::value_type>) && micron::is_invocable_v<Fn, const typename C::value_type *>
constexpr bool
all_of(const C &c, Fn fn) noexcept
{
  return all_of(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type>
constexpr bool
any_of(const C &c, Fn fn) noexcept
{
  return any_of(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires(!micron::is_invocable_v<Fn, const typename C::value_type>) && micron::is_invocable_v<Fn, const typename C::value_type *>
constexpr bool
any_of(const C &c, Fn fn) noexcept
{
  return any_of(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type>
constexpr bool
none_of(const C &c, Fn fn) noexcept
{
  return none_of(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires(!micron::is_invocable_v<Fn, const typename C::value_type>) && micron::is_invocable_v<Fn, const typename C::value_type *>
constexpr bool
none_of(const C &c, Fn fn) noexcept
{
  return none_of(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Cmp>
  requires(!micron::is_invocable_v<Cmp, const typename C::value_type> && !micron::is_invocable_v<Cmp, const typename C::value_type *>)
constexpr bool
all_of(const C &c, const Cmp &cmp) noexcept
{
  return all_of(c.begin(), c.end(), cmp);
}

template<is_iterable_container C, typename Cmp>
  requires(!micron::is_invocable_v<Cmp, const typename C::value_type> && !micron::is_invocable_v<Cmp, const typename C::value_type *>)
constexpr bool
any_of(const C &c, const Cmp &cmp) noexcept
{
  return any_of(c.begin(), c.end(), cmp);
}

template<is_iterable_container C, typename Cmp>
  requires(!micron::is_invocable_v<Cmp, const typename C::value_type> && !micron::is_invocable_v<Cmp, const typename C::value_type *>)
constexpr bool
none_of(const C &c, const Cmp &cmp) noexcept
{
  return none_of(c.begin(), c.end(), cmp);
}

namespace __impl
{
template<auto Fn, typename T>
constexpr bool
__test_at(T *it)
{
  if constexpr ( micron::is_invocable_v<decltype(Fn), const T> )
    return Fn(*it);
  else
    return Fn(it);
}
}      // namespace __impl

template<auto Fn, typename T>
constexpr bool
all_of(const T *first, const T *end) noexcept
{
  for ( ; first != end; ++first )
    if ( !__impl::__test_at<Fn>(first) ) return false;
  return true;
}

template<auto Fn, typename T>
constexpr bool
any_of(const T *first, const T *end) noexcept
{
  for ( ; first != end; ++first )
    if ( __impl::__test_at<Fn>(first) ) return true;
  return false;
}

template<auto Fn, typename T>
constexpr bool
none_of(const T *first, const T *end) noexcept
{
  for ( ; first != end; ++first )
    if ( __impl::__test_at<Fn>(first) ) return false;
  return true;
}

template<auto Fn, is_iterable_container C>
constexpr bool
all_of(const C &c) noexcept
{
  return all_of<Fn>(c.begin(), c.end());
}

template<auto Fn, is_iterable_container C>
constexpr bool
any_of(const C &c) noexcept
{
  return any_of<Fn>(c.begin(), c.end());
}

template<auto Fn, is_iterable_container C>
constexpr bool
none_of(const C &c) noexcept
{
  return none_of<Fn>(c.begin(), c.end());
}

// NOTE: find already narrows the comparand
template<typename T, class P>
  requires(micron::is_convertible_v<T, P>)
constexpr T *
find(T *first, T *end, const P &f) noexcept
{
  const usize n = static_cast<usize>(end - first);
  const usize i = __impl::scan_find(static_cast<const T *>(first), n, static_cast<T>(f));
  return i == n ? nullptr : first + i;
}

template<typename T, class P>
  requires(micron::is_convertible_v<T, P>)
constexpr const T *
find(const T *first, const T *end, const P &f) noexcept
{
  const usize n = static_cast<usize>(end - first);
  const usize i = __impl::scan_find(first, n, static_cast<T>(f));
  return i == n ? nullptr : first + i;
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T>
constexpr const T *
find_if(const T *first, const T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( fn(*first) ) return first;
  return nullptr;
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T>
constexpr T *
find_if(T *first, T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( fn(*first) ) return first;
  return nullptr;
}

template<typename T, typename Fn>
  requires(!micron::is_invocable_v<Fn, const T>) && micron::is_invocable_v<Fn, const T *>
constexpr const T *
find_if(const T *first, const T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( fn(first) ) return first;
  return nullptr;
}

template<typename T, typename Fn>
  requires(!micron::is_invocable_v<Fn, const T>) && micron::is_invocable_v<Fn, const T *>
constexpr T *
find_if(T *first, T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( fn(first) ) return first;
  return nullptr;
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T>
constexpr const T *
find_if_not(const T *first, const T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( !fn(*first) ) return first;
  return nullptr;
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T>
constexpr T *
find_if_not(T *first, T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( !fn(*first) ) return first;
  return nullptr;
}

template<typename T, typename Fn>
  requires(!micron::is_invocable_v<Fn, const T>) && micron::is_invocable_v<Fn, const T *>
constexpr const T *
find_if_not(const T *first, const T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( !fn(first) ) return first;
  return nullptr;
}

template<typename T, typename Fn>
  requires(!micron::is_invocable_v<Fn, const T>) && micron::is_invocable_v<Fn, const T *>
constexpr T *
find_if_not(T *first, T *end, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    if ( !fn(first) ) return first;
  return nullptr;
}

template<is_iterable_container C, class P>
  requires micron::convertible_to<P, typename C::value_type>
typename C::iterator
find(C &c, const P &v) noexcept
{
  return find(c.begin(), c.end(), v);
}

template<is_iterable_container C, class P>
  requires micron::convertible_to<P, typename C::value_type>
typename C::const_iterator
find(const C &c, const P &v) noexcept
{
  return find(c.begin(), c.end(), v);
}

template<is_iterable_container C, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type>
typename C::iterator
find_if(C &c, Fn fn) noexcept
{
  return find_if(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type>
typename C::const_iterator
find_if(const C &c, Fn fn) noexcept
{
  return find_if(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires(!micron::is_invocable_v<Fn, const typename C::value_type>) && micron::is_invocable_v<Fn, const typename C::value_type *>
typename C::iterator
find_if(C &c, Fn fn) noexcept
{
  return find_if(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires(!micron::is_invocable_v<Fn, const typename C::value_type>) && micron::is_invocable_v<Fn, const typename C::value_type *>
typename C::const_iterator
find_if(const C &c, Fn fn) noexcept
{
  return find_if(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type>
typename C::iterator
find_if_not(C &c, Fn fn) noexcept
{
  return find_if_not(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type>
typename C::const_iterator
find_if_not(const C &c, Fn fn) noexcept
{
  return find_if_not(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires(!micron::is_invocable_v<Fn, const typename C::value_type>) && micron::is_invocable_v<Fn, const typename C::value_type *>
typename C::iterator
find_if_not(C &c, Fn fn) noexcept
{
  return find_if_not(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires(!micron::is_invocable_v<Fn, const typename C::value_type>) && micron::is_invocable_v<Fn, const typename C::value_type *>
typename C::const_iterator
find_if_not(const C &c, Fn fn) noexcept
{
  return find_if_not(c.begin(), c.end(), fn);
}

template<typename T, class P>
  requires(micron::is_convertible_v<T, P>)
constexpr T *
find_last(T *first, T *end, const P &f) noexcept
{
  const usize n = static_cast<usize>(end - first);
  const usize i = __impl::scan_rfind(static_cast<const T *>(first), n, static_cast<T>(f));
  return i == n ? nullptr : first + i;
}

template<typename T, class P>
  requires(micron::is_convertible_v<T, P>)
constexpr const T *
find_last(const T *first, const T *end, const P &f) noexcept
{
  const usize n = static_cast<usize>(end - first);
  const usize i = __impl::scan_rfind(first, n, static_cast<T>(f));
  return i == n ? nullptr : first + i;
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T>
constexpr const T *
find_last_if(const T *first, const T *end, Fn fn) noexcept
{
  while ( end != first ) {
    --end;
    if ( fn(*end) ) return end;
  }
  return nullptr;
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T>
constexpr T *
find_last_if(T *first, T *end, Fn fn) noexcept
{
  while ( end != first ) {
    --end;
    if ( fn(*end) ) return end;
  }
  return nullptr;
}

template<typename T, typename Fn>
  requires(!micron::is_invocable_v<Fn, const T>) && micron::is_invocable_v<Fn, const T *>
constexpr const T *
find_last_if(const T *first, const T *end, Fn fn) noexcept
{
  while ( end != first ) {
    --end;
    if ( fn(end) ) return end;
  }
  return nullptr;
}

template<typename T, typename Fn>
  requires(!micron::is_invocable_v<Fn, const T>) && micron::is_invocable_v<Fn, const T *>
constexpr T *
find_last_if(T *first, T *end, Fn fn) noexcept
{
  while ( end != first ) {
    --end;
    if ( fn(end) ) return end;
  }
  return nullptr;
}

template<typename T, typename Fn>
  requires(!micron::is_invocable_v<Fn, const T>) && micron::is_invocable_v<Fn, const T *>
constexpr const T *
find_last_if_not(const T *first, const T *end, Fn fn) noexcept
{
  while ( end != first ) {
    --end;
    if ( !fn(end) ) return end;
  }
  return nullptr;
}

template<typename T, typename Fn>
  requires(!micron::is_invocable_v<Fn, const T>) && micron::is_invocable_v<Fn, const T *>
constexpr T *
find_last_if_not(T *first, T *end, Fn fn) noexcept
{
  while ( end != first ) {
    --end;
    if ( !fn(end) ) return end;
  }
  return nullptr;
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T>
constexpr T *
find_last_if_not(T *first, T *end, Fn fn) noexcept
{
  while ( end != first ) {
    --end;
    if ( !fn(*end) ) return end;
  }
  return nullptr;
}

template<is_iterable_container C, class P>
  requires micron::convertible_to<P, typename C::value_type>
typename C::iterator
find_last(C &c, const P &v) noexcept
{
  return find_last(c.begin(), c.end(), v);
}

template<is_iterable_container C, class P>
  requires micron::convertible_to<P, typename C::value_type>
typename C::const_iterator
find_last(const C &c, const P &v) noexcept
{
  return find_last(c.begin(), c.end(), v);
}

template<is_iterable_container C, typename Fn>
  requires(micron::is_invocable_v<Fn, const typename C::value_type> || micron::is_invocable_v<Fn, const typename C::value_type *>)
typename C::iterator
find_last_if(C &c, Fn fn) noexcept
{
  return find_last_if(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires(micron::is_invocable_v<Fn, const typename C::value_type> || micron::is_invocable_v<Fn, const typename C::value_type *>)
typename C::const_iterator
find_last_if(const C &c, Fn fn) noexcept
{
  return find_last_if(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires(micron::is_invocable_v<Fn, const typename C::value_type> || micron::is_invocable_v<Fn, const typename C::value_type *>)
typename C::iterator
find_last_if_not(C &c, Fn fn) noexcept
{
  return find_last_if_not(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires(micron::is_invocable_v<Fn, const typename C::value_type> || micron::is_invocable_v<Fn, const typename C::value_type *>)
typename C::const_iterator
find_last_if_not(const C &c, Fn fn) noexcept
{
  return find_last_if_not(c.begin(), c.end(), fn);
}

// last occurrence of [pfirst,pend) in [first,end)
template<typename T, class P>
constexpr const T *
find_end(const T *first, const T *end, const P *pfirst, const P *pend) noexcept
{
  if ( pfirst == pend ) return end;
  const usize n = static_cast<usize>(end - first);
  const usize m = static_cast<usize>(pend - pfirst);
  if ( m > n ) return nullptr;

  usize hit;
  if ( m >= __impl::kmp_min_width and m <= __impl::kmp_stack_max ) {
    __impl::kmp_slot tbl[__impl::kmp_stack_max];
    __impl::kmp_table_rev<T>(pfirst, m, tbl);
    hit = __impl::kmp_rscan(first, n, pfirst, m, tbl);
  } else if constexpr ( micron::is_integral_v<T> && micron::is_integral_v<P> ) {
    hit = m > __impl::kmp_stack_max ? __impl::__long_search<true>(first, n, pfirst, m) : __impl::skip_rscan(first, n, pfirst, m);
  } else {
    hit = __impl::skip_rscan(first, n, pfirst, m);
  }
  return hit == n ? nullptr : first + hit;
}

template<typename T, class P, typename Fn>
  requires micron::is_invocable_v<Fn, const T *, const P *>
constexpr const T *
find_end(const T *first, const T *end, const P *pfirst, const P *pend, Fn fn) noexcept
{
  if ( pfirst == pend ) return end;
  const auto m = pend - pfirst;
  if ( m > end - first ) return nullptr;
  for ( auto pos = end - m;; --pos ) {
    auto j = m;
    while ( j && fn(pos + (j - 1), pfirst + (j - 1)) ) --j;
    if ( !j ) return pos;
    if ( pos == first ) return nullptr;
  }
}

template<is_iterable_container C, is_iterable_container P>
const typename C::value_type *
find_end(const C &c, const P &p) noexcept
{
  return find_end(c.begin(), c.end(), p.begin(), p.end());
}

template<is_iterable_container C, is_iterable_container P, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type *, const typename P::value_type *>
const typename C::value_type *
find_end(const C &c, const P &p, Fn fn) noexcept
{
  return find_end(c.begin(), c.end(), p.begin(), p.end(), fn);
}

// O(n+k) for a byte-wide element
template<typename T, class P>
const T *
find_first_of(const T *first, const T *end, const P *sfirst, const P *send) noexcept
{
  const usize n = static_cast<usize>(end - first);
  const usize k = static_cast<usize>(send - sfirst);
  const usize i = __impl::scan_find_first_of(first, n, sfirst, k);
  return i == n ? nullptr : first + i;
}

template<typename T, class P, typename Fn>
  requires micron::is_invocable_v<Fn, const T *, const P *>
const T *
find_first_of(const T *first, const T *end, const P *sfirst, const P *send, Fn fn) noexcept
{
  for ( ; first != end; ++first )
    for ( const P *s = sfirst; s != send; ++s )
      if ( fn(first, s) ) return first;
  return nullptr;
}

template<is_iterable_container C, is_iterable_container S>
  requires micron::is_same_v<typename C::value_type, typename S::value_type>
const typename C::value_type *
find_first_of(const C &c, const S &s) noexcept
{
  return find_first_of(c.begin(), c.end(), s.begin(), s.end());
}

template<is_iterable_container C, is_iterable_container S, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type *, const typename S::value_type *>
const typename C::value_type *
find_first_of(const C &c, const S &s, Fn fn) noexcept
{
  return find_first_of(c.begin(), c.end(), s.begin(), s.end(), fn);
}

template<auto Fn, typename T>
constexpr const T *
find_if(const T *first, const T *end) noexcept
{
  for ( ; first != end; ++first )
    if ( __impl::__test_at<Fn>(first) ) return first;
  return nullptr;
}

template<auto Fn, typename T>
constexpr T *
find_if(T *first, T *end) noexcept
{
  for ( ; first != end; ++first )
    if ( __impl::__test_at<Fn>(first) ) return first;
  return nullptr;
}

template<auto Fn, typename T>
constexpr const T *
find_if_not(const T *first, const T *end) noexcept
{
  for ( ; first != end; ++first )
    if ( !__impl::__test_at<Fn>(first) ) return first;
  return nullptr;
}

template<auto Fn, typename T>
constexpr T *
find_if_not(T *first, T *end) noexcept
{
  for ( ; first != end; ++first )
    if ( !__impl::__test_at<Fn>(first) ) return first;
  return nullptr;
}

template<auto Fn, typename T>
constexpr const T *
find_last_if(const T *first, const T *end) noexcept
{
  while ( end != first ) {
    --end;
    if ( __impl::__test_at<Fn>(end) ) return end;
  }
  return nullptr;
}

template<auto Fn, typename T>
constexpr T *
find_last_if(T *first, T *end) noexcept
{
  while ( end != first ) {
    --end;
    if ( __impl::__test_at<Fn>(end) ) return end;
  }
  return nullptr;
}

template<auto Fn, typename T>
constexpr const T *
find_last_if_not(const T *first, const T *end) noexcept
{
  while ( end != first ) {
    --end;
    if ( !__impl::__test_at<Fn>(end) ) return end;
  }
  return nullptr;
}

template<auto Fn, typename T>
constexpr T *
find_last_if_not(T *first, T *end) noexcept
{
  while ( end != first ) {
    --end;
    if ( !__impl::__test_at<Fn>(end) ) return end;
  }
  return nullptr;
}

template<auto Fn, is_iterable_container C>
typename C::const_iterator
find_if(const C &c) noexcept
{
  return find_if<Fn>(c.begin(), c.end());
}

template<auto Fn, is_iterable_container C>
typename C::iterator
find_if(C &c) noexcept
{
  return find_if<Fn>(c.begin(), c.end());
}

template<auto Fn, is_iterable_container C>
typename C::const_iterator
find_if_not(const C &c) noexcept
{
  return find_if_not<Fn>(c.begin(), c.end());
}

template<auto Fn, is_iterable_container C>
typename C::iterator
find_if_not(C &c) noexcept
{
  return find_if_not<Fn>(c.begin(), c.end());
}

template<auto Fn, is_iterable_container C>
typename C::const_iterator
find_last_if(const C &c) noexcept
{
  return find_last_if<Fn>(c.begin(), c.end());
}

template<auto Fn, is_iterable_container C>
typename C::iterator
find_last_if(C &c) noexcept
{
  return find_last_if<Fn>(c.begin(), c.end());
}

template<auto Fn, is_iterable_container C>
typename C::const_iterator
find_last_if_not(const C &c) noexcept
{
  return find_last_if_not<Fn>(c.begin(), c.end());
}

template<auto Fn, is_iterable_container C>
typename C::iterator
find_last_if_not(C &c) noexcept
{
  return find_last_if_not<Fn>(c.begin(), c.end());
}

template<typename T>
constexpr const T *
adjacent_find(const T *first, const T *end) noexcept
{
  if ( first == end ) return nullptr;
  for ( const T *next = first + 1; next != end; ++first, ++next )
    if ( *first == *next ) return first;
  return nullptr;
}

template<typename T>
constexpr T *
adjacent_find(T *first, T *end) noexcept
{
  if ( first == end ) return nullptr;
  for ( T *next = first + 1; next != end; ++first, ++next )
    if ( *first == *next ) return first;
  return nullptr;
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T *, const T *>
constexpr const T *
adjacent_find(const T *first, const T *end, Fn fn) noexcept
{
  if ( first == end ) return nullptr;
  for ( const T *next = first + 1; next != end; ++first, ++next )
    if ( fn(first, next) ) return first;
  return nullptr;
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T *, const T *>
constexpr T *
adjacent_find(T *first, T *end, Fn fn) noexcept
{
  if ( first == end ) return nullptr;
  for ( T *next = first + 1; next != end; ++first, ++next )
    if ( fn(first, next) ) return first;
  return nullptr;
}

template<is_iterable_container C>
typename C::const_iterator
adjacent_find(const C &c) noexcept
{
  return adjacent_find(c.begin(), c.end());
}

template<is_iterable_container C>
typename C::iterator
adjacent_find(C &c) noexcept
{
  return adjacent_find(c.begin(), c.end());
}

template<is_iterable_container C, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type *, const typename C::value_type *>
typename C::const_iterator
adjacent_find(const C &c, Fn fn) noexcept
{
  return adjacent_find(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type *, const typename C::value_type *>
typename C::iterator
adjacent_find(C &c, Fn fn) noexcept
{
  return adjacent_find(c.begin(), c.end(), fn);
}

template<typename T, class P>
  requires(micron::is_convertible_v<T, P>)
constexpr umax_t
count(const T *first, const T *end, const P &v) noexcept
{
  return static_cast<umax_t>(__impl::scan_count(first, static_cast<usize>(end - first), static_cast<T>(v)));
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T>
constexpr umax_t
count_if(const T *first, const T *end, Fn fn) noexcept
{
  umax_t n = 0;
  for ( ; first != end; ++first )
    if ( fn(*first) ) ++n;
  return n;
}

template<typename T, typename Fn>
  requires(!micron::is_invocable_v<Fn, const T>) && micron::is_invocable_v<Fn, const T *>
constexpr umax_t
count_if(const T *first, const T *end, Fn fn) noexcept
{
  umax_t n = 0;
  for ( ; first != end; ++first )
    if ( fn(first) ) ++n;
  return n;
}

template<is_iterable_container C, class P>
  requires micron::convertible_to<P, typename C::value_type>
umax_t
count(const C &c, const P &v) noexcept
{
  return count(c.begin(), c.end(), v);
}

template<is_iterable_container C, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type>
umax_t
count_if(const C &c, Fn fn) noexcept
{
  return count_if(c.begin(), c.end(), fn);
}

template<is_iterable_container C, typename Fn>
  requires(!micron::is_invocable_v<Fn, const typename C::value_type>) && micron::is_invocable_v<Fn, const typename C::value_type *>
umax_t
count_if(const C &c, Fn fn) noexcept
{
  return count_if(c.begin(), c.end(), fn);
}

template<auto Fn, typename T>
constexpr umax_t
count_if(const T *first, const T *end) noexcept
{
  umax_t n = 0;
  for ( ; first != end; ++first )
    if ( __impl::__test_at<Fn>(first) ) ++n;
  return n;
}

template<auto Fn, is_iterable_container C>
constexpr umax_t
count_if(const C &c) noexcept
{
  return count_if<Fn>(c.begin(), c.end());
}

template<typename T>
constexpr micron::pair<const T *, const T *>
mismatch(const T *first1, const T *end1, const T *first2) noexcept
{
  const usize d = __impl::scan_mismatch(first1, first2, static_cast<usize>(end1 - first1));
  return { first1 + d, first2 + d };
}

template<typename T>
constexpr micron::pair<const T *, const T *>
mismatch(const T *first1, const T *end1, const T *first2, const T *end2) noexcept
{
  const usize n1 = static_cast<usize>(end1 - first1);
  const usize n2 = static_cast<usize>(end2 - first2);
  const usize d = __impl::scan_mismatch(first1, first2, n1 < n2 ? n1 : n2);
  return { first1 + d, first2 + d };
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T *, const T *>
constexpr micron::pair<const T *, const T *>
mismatch(const T *first1, const T *end1, const T *first2, Fn fn) noexcept
{
  for ( ; first1 != end1 && fn(first1, first2); ++first1, ++first2 );
  return { first1, first2 };
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T *, const T *>
constexpr micron::pair<const T *, const T *>
mismatch(const T *first1, const T *end1, const T *first2, const T *end2, Fn fn) noexcept
{
  for ( ; first1 != end1 && first2 != end2 && fn(first1, first2); ++first1, ++first2 );
  return { first1, first2 };
}

template<is_iterable_container C1, is_iterable_container C2>
  requires micron::is_same_v<typename C1::value_type, typename C2::value_type>
micron::pair<const typename C1::value_type *, const typename C2::value_type *>
mismatch(const C1 &a, const C2 &b) noexcept
{
  return mismatch(a.begin(), a.end(), b.begin(), b.end());
}

template<is_iterable_container C1, is_iterable_container C2, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C1::value_type *, const typename C2::value_type *>
micron::pair<const typename C1::value_type *, const typename C2::value_type *>
mismatch(const C1 &a, const C2 &b, Fn fn) noexcept
{
  return mismatch(a.begin(), a.end(), b.begin(), b.end(), fn);
}

template<typename T>
constexpr bool
equal(const T *first1, const T *end1, const T *first2) noexcept
{
  return __impl::scan_equal(first1, first2, static_cast<usize>(end1 - first1));
}

template<typename T>
constexpr bool
equal(const T *first1, const T *end1, const T *first2, const T *end2) noexcept
{
  if ( (end1 - first1) != (end2 - first2) ) return false;
  return equal(first1, end1, first2);
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T *, const T *>
constexpr bool
equal(const T *first1, const T *end1, const T *first2, Fn fn) noexcept
{
  for ( ; first1 != end1; ++first1, ++first2 )
    if ( !fn(first1, first2) ) return false;
  return true;
}

template<is_iterable_container C1, is_iterable_container C2>
  requires micron::is_same_v<typename C1::value_type, typename C2::value_type>
bool
equal(const C1 &a, const C2 &b) noexcept
{
  return equal(a.begin(), a.end(), b.begin(), b.end());
}

template<is_iterable_container C1, is_iterable_container C2, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C1::value_type *, const typename C2::value_type *>
bool
equal(const C1 &a, const C2 &b, Fn fn) noexcept
{
  if ( a.size() != b.size() ) return false;
  return equal(a.begin(), a.end(), b.begin(), fn);
}

// first occurrence of [pfirst,pend) in [first,end)
template<typename T, class P>
constexpr const T *
search(const T *first, const T *end, const P *pfirst, const P *pend) noexcept
{
  const usize n = static_cast<usize>(end - first);
  const usize m = static_cast<usize>(pend - pfirst);
  if ( m == 0 ) return n == 0 ? nullptr : first;
  if ( m > n ) return nullptr;

  usize hit;
  if ( m >= __impl::kmp_min_width and m <= __impl::kmp_stack_max ) {
    __impl::kmp_slot tbl[__impl::kmp_stack_max];
    __impl::kmp_table<T>(pfirst, m, tbl);
    hit = __impl::kmp_scan(first, n, pfirst, m, tbl);
  } else if constexpr ( micron::is_integral_v<T> && micron::is_integral_v<P> ) {
    hit = m > __impl::kmp_stack_max ? __impl::__long_search<false>(first, n, pfirst, m) : __impl::skip_scan(first, n, pfirst, m);
  } else {
    hit = __impl::skip_scan(first, n, pfirst, m);
  }
  return hit == n ? nullptr : first + hit;
}

template<typename T, class P, typename Fn>
  requires micron::is_invocable_v<Fn, const T *, const P *>
constexpr const T *
search(const T *first, const T *end, const P *pfirst, const P *pend, Fn fn) noexcept
{
  for ( ; first != end; ++first ) {
    const T *it1 = first;
    const P *it2 = pfirst;
    while ( it1 != end && it2 != pend && fn(it1, it2) ) {
      ++it1;
      ++it2;
    }
    if ( it2 == pend ) return first;
  }
  return nullptr;
}

// first run of n consecutive elements equal to value, O(len)
template<typename T, class P>
constexpr const T *
search_n(const T *first, const T *end, usize n, const P &value) noexcept
{
  const usize len = static_cast<usize>(end - first);
  if ( n == 0 ) return len == 0 ? nullptr : first;
  if ( n > len ) return nullptr;
  const T needle = static_cast<T>(value);

  if ( n == 1 ) {
    const usize i = __impl::scan_find(first, len, needle);
    return i == len ? nullptr : first + i;
  }
  // Skip candidates whose final element differs. The backward probe never reads beyond the range.
  usize i = 0;
  while ( i <= len - n ) {
    usize j = n;
    while ( j && first[i + j - 1] == needle ) --j;
    if ( j == 0 ) return first + i;
    i += j;
  }
  return nullptr;
}

template<typename T, class P, typename Fn>
  requires micron::is_invocable_v<Fn, const T *, const P *>
constexpr const T *
search_n(const T *first, const T *end, usize n, const P &value, Fn fn) noexcept
{
  if ( !n ) return first != end ? first : nullptr;
  if ( n > static_cast<usize>(end - first) ) return nullptr;
  usize run = 0;
  for ( ; first != end; ++first ) {
    run = fn(first, micron::addressof(value)) ? run + 1 : 0;
    if ( run == n ) return first - (n - 1);
  }
  return nullptr;
}

template<is_iterable_container C, is_iterable_container P>
const typename C::value_type *
search(const C &c, const P &p) noexcept
{
  return search(c.begin(), c.end(), p.begin(), p.end());
}

template<is_iterable_container C, is_iterable_container P, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type *, const typename P::value_type *>
const typename C::value_type *
search(const C &c, const P &p, Fn fn) noexcept
{
  return search(c.begin(), c.end(), p.begin(), p.end(), fn);
}

template<is_iterable_container C, class V>
const typename C::value_type *
search_n(const C &c, usize n, const V &v) noexcept
{
  return search_n(c.begin(), c.end(), n, v);
}

template<is_iterable_container C, class V, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type *, const V *>
const typename C::value_type *
search_n(const C &c, usize n, const V &v, Fn fn) noexcept
{
  return search_n(c.begin(), c.end(), n, v, fn);
}

template<typename T, class P>
  requires(micron::is_convertible_v<T, P>)
constexpr bool
contains(const T *first, const T *end, const P &v) noexcept
{
  return find(first, end, v) != nullptr;
}

template<typename T, class P>
constexpr bool
contains_subrange(const T *first, const T *end, const P *pfirst, const P *pend) noexcept
{
  return search(first, end, pfirst, pend) != nullptr;
}

template<is_iterable_container C, class P>
  requires micron::convertible_to<P, typename C::value_type>
bool
contains(const C &c, const P &v) noexcept
{
  return contains(c.begin(), c.end(), v);
}

template<is_iterable_container C, typename Fn>
  requires(micron::is_invocable_v<Fn, const typename C::value_type> || micron::is_invocable_v<Fn, const typename C::value_type *>)
bool
contains_if(const C &c, Fn fn) noexcept
{
  return find_if(c.begin(), c.end(), fn) != nullptr;
}

template<is_iterable_container C, is_iterable_container P>
  requires micron::is_same_v<typename C::value_type, typename P::value_type>
bool
contains_subrange(const C &c, const P &p) noexcept
{
  return contains_subrange(c.begin(), c.end(), p.begin(), p.end());
}

template<typename T>
constexpr bool
starts_with(const T *first, const T *end, const T *pfirst, const T *pend) noexcept
{
  const auto n = pend - pfirst;
  return n <= end - first && __impl::scan_equal(first, pfirst, static_cast<usize>(n));
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T *, const T *>
constexpr bool
starts_with(const T *first, const T *end, const T *pfirst, const T *pend, Fn fn) noexcept
{
  for ( ; pfirst != pend; ++first, ++pfirst ) {
    if ( first == end || !fn(first, pfirst) ) return false;
  }
  return true;
}

template<typename T>
constexpr bool
ends_with(const T *first, const T *end, const T *pfirst, const T *pend) noexcept
{
  const auto n = end - first;
  const auto pn = pend - pfirst;
  if ( pn > n ) return false;
  return equal(end - pn, end, pend - pn);
}

template<typename T, typename Fn>
  requires micron::is_invocable_v<Fn, const T *, const T *>
constexpr bool
ends_with(const T *first, const T *end, const T *pfirst, const T *pend, Fn fn) noexcept
{
  const auto n = end - first;
  const auto pn = pend - pfirst;
  if ( pn > n ) return false;
  return equal(end - pn, end, pend - pn, fn);
}

template<is_iterable_container C, is_iterable_container P>
  requires micron::is_same_v<typename C::value_type, typename P::value_type>
bool
starts_with(const C &c, const P &p) noexcept
{
  return starts_with(c.begin(), c.end(), p.begin(), p.end());
}

template<is_iterable_container C, is_iterable_container P, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type *, const typename P::value_type *>
bool
starts_with(const C &c, const P &p, Fn fn) noexcept
{
  return starts_with(c.begin(), c.end(), p.begin(), p.end(), fn);
}

template<is_iterable_container C, is_iterable_container P>
  requires micron::is_same_v<typename C::value_type, typename P::value_type>
bool
ends_with(const C &c, const P &p) noexcept
{
  return ends_with(c.begin(), c.end(), p.begin(), p.end());
}

template<is_iterable_container C, is_iterable_container P, typename Fn>
  requires micron::is_invocable_v<Fn, const typename C::value_type *, const typename P::value_type *>
bool
ends_with(const C &c, const P &p, Fn fn) noexcept
{
  return ends_with(c.begin(), c.end(), p.begin(), p.end(), fn);
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// map overloads
//
// TODO: add more

template<is_map_class M, typename Fn>
  requires micron::is_invocable_v<Fn, const typename M::key_type &, const typename M::mapped_type &>
bool
all_of(const M &m, Fn fn) noexcept
{
  bool r = true;
  __impl::visit_kv(m, [&](const auto &k, const auto &v) {
    if ( r && !fn(k, v) ) r = false;
  });
  return r;
}

template<is_map_class M, typename Fn>
  requires micron::is_invocable_v<Fn, const typename M::key_type &, const typename M::mapped_type &>
bool
any_of(const M &m, Fn fn) noexcept
{
  bool r = false;
  __impl::visit_kv(m, [&](const auto &k, const auto &v) {
    if ( !r && fn(k, v) ) r = true;
  });
  return r;
}

template<is_map_class M, typename Fn>
  requires micron::is_invocable_v<Fn, const typename M::key_type &, const typename M::mapped_type &>
bool
none_of(const M &m, Fn fn) noexcept
{
  return !any_of(m, fn);
}

template<is_map_class M, typename Fn>
  requires micron::is_invocable_v<Fn, const typename M::key_type &, const typename M::mapped_type &>
umax_t
count_if(const M &m, Fn fn) noexcept
{
  umax_t n = 0;
  __impl::visit_kv(m, [&](const auto &k, const auto &v) {
    if ( fn(k, v) ) ++n;
  });
  return n;
}

template<is_map_class M, typename P>
  requires micron::convertible_to<P, typename M::mapped_type>
umax_t
count(const M &m, const P &v) noexcept
{
  umax_t n = 0;
  __impl::visit_kv(m, [&](const auto &, const auto &mv) {
    if ( mv == static_cast<typename M::mapped_type>(v) ) ++n;
  });
  return n;
}

template<is_map_class M, typename P>
  requires micron::convertible_to<P, typename M::mapped_type>
const typename M::mapped_type *
find(const M &m, const P &v) noexcept
{
  const typename M::mapped_type *p = nullptr;
  __impl::visit_kv(m, [&](const auto &, const auto &mv) {
    if ( !p && mv == static_cast<typename M::mapped_type>(v) ) p = micron::addressof(mv);
  });
  return p;
}

template<is_map_class M, typename P>
  requires micron::convertible_to<P, typename M::mapped_type>
bool
contains(const M &m, const P &v) noexcept
{
  return find(m, v) != nullptr;
}

template<is_map_class M, typename Fn>
  requires micron::is_invocable_v<Fn, const typename M::key_type &, const typename M::mapped_type &>
const typename M::mapped_type *
find_if(const M &m, Fn fn) noexcept
{
  const typename M::mapped_type *p = nullptr;
  __impl::visit_kv(m, [&](const auto &k, const auto &v) {
    if ( !p && fn(k, v) ) p = micron::addressof(v);
  });
  return p;
}

};      // namespace micron
