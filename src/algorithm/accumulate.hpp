//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"

#include "../bits/__visit_kv.hpp"
#include "../math/generic.hpp"
#include "../memory/actions.hpp"
#include "../memory/memory.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

namespace micron
{

template<class T, typename Acc>
constexpr Acc
accumulate(const T *first, const T *end, Acc init) noexcept
{
  for ( ; first != end; ++first ) init = micron::move(init) + *first;
  return init;
}

template<class T, typename Acc, typename Fn>
  requires micron::is_invocable_v<Fn, Acc, const T &>
constexpr Acc
accumulate(const T *first, const T *end, Acc init, Fn fn) noexcept
{
  for ( ; first != end; ++first ) init = fn(micron::move(init), *first);
  return init;
}

template<class T, typename Acc>
constexpr Acc
accumulate(const T *first, const T *end, Acc init, usize limit) noexcept
{
  for ( u64 i = 0; first != end and i < limit; ++first, ++i ) init = micron::move(init) + *first;
  return init;
}

template<class T, typename Acc, typename Fn>
  requires micron::is_invocable_v<Fn, Acc, const T &>
constexpr Acc
accumulate(const T *first, const T *end, Acc init, Fn fn, usize limit) noexcept
{
  for ( u64 i = 0; first != end and i < limit; ++first, ++i ) init = fn(micron::move(init), *first);
  return init;
}

template<is_iterable_container C, typename Acc = typename C::value_type>
constexpr Acc
accumulate(const C &c, Acc init = Acc{}) noexcept
{
  return accumulate(c.begin(), c.end(), micron::move(init));
}

template<is_iterable_container C, typename Acc, typename Fn>
  requires micron::is_invocable_v<Fn, Acc, const typename C::value_type &>
constexpr Acc
accumulate(const C &c, Acc init, Fn fn) noexcept
{
  return accumulate(c.begin(), c.end(), micron::move(init), fn);
}

template<is_iterable_container C, typename Acc = typename C::value_type>
constexpr Acc
accumulate(const C &c, Acc init, usize limit) noexcept
{
  return accumulate(c.begin(), c.end(), micron::move(init), limit);
}

template<is_iterable_container C, typename Acc, typename Fn>
  requires micron::is_invocable_v<Fn, Acc, const typename C::value_type &>
constexpr Acc
accumulate(const C &c, Acc init, Fn fn, usize limit) noexcept
{
  return accumulate(c.begin(), c.end(), micron::move(init), fn, limit);
}

template<auto Fn, typename T, typename Acc>
constexpr Acc
accumulate(const T *first, const T *end, Acc init) noexcept
{
  for ( ; first != end; ++first ) init = Fn(micron::move(init), *first);
  return init;
}

template<auto Fn, typename T, typename Acc>
constexpr Acc
accumulate(const T *first, const T *end, Acc init, usize limit) noexcept
{
  for ( u64 i = 0; first != end && i < limit; ++first, ++i ) init = Fn(micron::move(init), *first);
  return init;
}

template<auto Fn, is_iterable_container C, typename Acc = typename C::value_type>
constexpr Acc
accumulate(const C &c, Acc init = Acc{}) noexcept
{
  return accumulate<Fn>(c.begin(), c.end(), micron::move(init));
}

template<auto Fn, is_iterable_container C, typename Acc = typename C::value_type>
constexpr Acc
accumulate(const C &c, Acc init, usize limit) noexcept
{
  return accumulate<Fn>(c.begin(), c.end(), micron::move(init), limit);
}

template<is_map_class M, typename Acc = typename M::mapped_type>
constexpr Acc
accumulate(const M &m, Acc init = Acc{}) noexcept
{
  __impl::visit_kv(m, [&](const auto &, const auto &v) { init = micron::move(init) + v; });
  return init;
}

template<is_map_class M, typename Acc, typename Fn>
  requires micron::is_invocable_v<Fn, Acc, const typename M::key_type &, const typename M::mapped_type &>
constexpr Acc
accumulate(const M &m, Acc init, Fn fn) noexcept
{
  __impl::visit_kv(m, [&](const auto &k, const auto &v) { init = fn(micron::move(init), k, v); });
  return init;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// Numeric ranges. All scans allow the output to start at first.

namespace __impl
{
struct __scan_plus {
  constexpr auto
  operator()(const auto &a, const auto &b) const
  {
    return a + b;
  }
};

struct __scan_minus {
  constexpr auto
  operator()(const auto &a, const auto &b) const
  {
    return a - b;
  }
};
}      // namespace __impl

template<typename T, typename V>
constexpr void
iota(T *first, T *end, V value)
{
  if ( first == end ) return;
  *first = value;
  while ( ++first != end ) *first = ++value;
}

template<is_iterable_container C, typename V>
constexpr C &
iota(C &c, V value)
{
  micron::iota(c.begin(), c.end(), value);
  return c;
}

template<typename T, typename O, typename Fn, typename Acc>
constexpr O *
inclusive_scan(const T *first, const T *end, O *out, Fn fn, Acc init)
{
  for ( ; first != end; ++first ) {
    init = fn(micron::move(init), *first);
    *out++ = init;
  }
  return out;
}

template<typename T, typename O, typename Fn = __impl::__scan_plus>
constexpr O *
inclusive_scan(const T *first, const T *end, O *out, Fn fn = {})
{
  if ( first == end ) return out;
  T init = *first++;
  *out++ = init;
  return micron::inclusive_scan(first, end, out, micron::move(fn), micron::move(init));
}

template<typename T, typename O, typename Acc, typename Fn = __impl::__scan_plus>
constexpr O *
exclusive_scan(const T *first, const T *end, O *out, Acc init, Fn fn = {})
{
  for ( ; first != end; ++first ) {
    auto next = fn(init, *first);
    *out++ = init;
    init = micron::move(next);
  }
  return out;
}

template<typename T, typename O, typename Fn = __impl::__scan_minus>
constexpr O *
adjacent_difference(const T *first, const T *end, O *out, Fn fn = {})
{
  if ( first == end ) return out;
  T prev = *first++;
  *out++ = prev;
  for ( ; first != end; ++first ) {
    T current = *first;
    *out++ = fn(current, micron::move(prev));
    prev = micron::move(current);
  }
  return out;
}

}      // namespace micron
