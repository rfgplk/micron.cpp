//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// counting sort
//   time:  O(n + range)
//   space: O(n + range)
//   stable: yes
//
//   best when key span = O(n); wide / sparse / domain-overflowing spans auto-fall
//   back to radix (O(n) memory, no span-sized alloc). key-projection overload
//   sorts structs by a derived integer key

#include "../concepts.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

#include "radix.hpp"

namespace micron
{
namespace sort
{
template<is_iterable_container T, typename KeyFn>
void
__counting_impl(T &arr, KeyFn key)
{
  using key_t = micron::remove_cvref_t<decltype(key(arr[0]))>;
  const usize n = arr.size();
  if ( n < 2 ) return;      // empty / single element: already sorted

  key_t kmin = key(arr[0]), kmax = kmin;
  for ( usize i = 1; i < n; ++i ) {
    key_t k = key(arr[i]);
    if ( k < kmin ) kmin = k;
    if ( kmax < k ) kmax = k;
  }

  using U = __radix_uint<key_t>;
  const U bias = static_cast<U>(kmin);
  const U span = static_cast<U>(kmax) - bias;
  if ( !span ) return;
  if ( span > 4u * static_cast<U>(n) || span >= (1u << 27) ) {
    radix(arr, key);
    return;
  }

  const usize range = static_cast<usize>(span) + 1;
  auto index = [&](const auto &v) { return static_cast<usize>(static_cast<U>(key(v)) - bias); };
  __sort_scratch<usize> bbuf(range);
  usize *bucket = bbuf.get();
  for ( usize i = 0; i < range; ++i ) bucket[i] = 0;
  for ( usize i = 0; i < n; ++i ) ++bucket[index(arr[i])];
  for ( usize i = 1; i < range; ++i ) bucket[i] += bucket[i - 1];

  __sort_scratch<__sort_slot<typename T::value_type>> scratch(n);
  auto *tmp = scratch.get();
  for ( usize i = n; i-- > 0; ) tmp[--bucket[index(arr[i])]].put(arr[i]);
  for ( usize i = 0; i < n; ++i ) arr[i] = tmp[i].value;
}

template<is_iterable_container T>
  requires micron::is_integral_v<typename T::value_type>
void
counting(T &arr)
{
  __counting_impl(arr, [](const auto &e) { return e; });
}

template<is_iterable_container T, typename KeyFn>
  requires(is_integral_key_fn<KeyFn, T> && micron::is_trivially_copyable_v<typename T::value_type>)
void
counting(T &arr, KeyFn key)
{
  __counting_impl(arr, key);
}

};      // namespace sort
};      // namespace micron
