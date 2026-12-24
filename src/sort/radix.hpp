//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// radix sort
//   time:  O(n * ceil(keybits/8))
//   space: O(n)
//   stable: yes (non-comparison)
//
//   use: large integer/float arrays; key-projection overloads sort structs by key

#include "../algorithm/algorithm.hpp"
#include "../math/generic.hpp"
#include "../memory/addr.hpp"
#include "../memory/memory.hpp"
#include "../memory/placement_new.hpp"
#include "../memory/new.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

#include "../concepts.hpp"
#include "merge.hpp"

namespace micron
{
namespace sort
{

template<typename U> struct __sort_scratch {
  U *p;

  explicit __sort_scratch(usize n) : p(n ? new U[n] : nullptr) { }

  ~__sort_scratch() { delete[] p; }

  __sort_scratch(const __sort_scratch &) = delete;
  __sort_scratch &operator=(const __sort_scratch &) = delete;

  U *
  get() noexcept
  {
    return p;
  }
};

// Copying a view can alias its input. Scatter into independent slots, without
// requiring a default constructor or an initial copy of every record.
template<typename V> union __sort_slot {
  V value;

  __sort_slot() noexcept { }

  void
  put(const V &v)
  {
    ::new (micron::addressof(value)) V(v);
  }
};

template<typename K>
using __radix_uint = micron::make_unsigned_t<micron::conditional_t<(sizeof(K) > sizeof(umax_t)), K, umax_t>>;

template<typename V, typename Range, typename KeyFn>
void
__radix_bytes(Range &arr, usize n, usize passes, KeyFn key)
{
  if ( !passes ) return;
  __sort_scratch<__sort_slot<V>> scratch(n);
  auto *tmp = scratch.get();
  for ( usize pass = 0; pass < passes; ++pass ) {
    auto scatter = [&](auto read, auto write) {
      auto digit = [&](const V &v) { return static_cast<u8>(key(v) >> (pass * 8)); };
      usize count[256]{};
      for ( usize i = 0; i < n; ++i ) ++count[digit(read(i))];
      for ( usize i = 1; i < 256; ++i ) count[i] += count[i - 1];
      for ( usize i = n; i-- > 0; ) {
        const V &v = read(i);
        write(--count[digit(v)], v);
      }
    };
    if ( pass & 1 )
      scatter([&](usize i) -> const V & { return tmp[i].value; }, [&](usize i, const V &v) { arr[i] = v; });
    else
      scatter([&](usize i) -> const V & { return arr[i]; }, [&](usize i, const V &v) { tmp[i].put(v); });
  }
  if ( passes & 1 )
    for ( usize i = 0; i < n; ++i ) arr[i] = tmp[i].value;
}

template<typename V, typename Range, typename KeyFn>
void
__radix_range(Range &arr, usize n, KeyFn key)
{
  if ( n < 2 ) return;
  using key_t = micron::remove_cvref_t<decltype(key(arr[0]))>;
  using U = __radix_uint<key_t>;
  key_t kmin = key(arr[0]), kmax = kmin;
  for ( usize i = 1; i < n; ++i ) {
    key_t k = key(arr[i]);
    if ( k < kmin ) kmin = k;
    if ( kmax < k ) kmax = k;
  }
  const U bias = static_cast<U>(kmin);
  usize passes = 0;
  for ( U span = static_cast<U>(kmax) - bias; span; span >>= 8 ) ++passes;
  __radix_bytes<V>(arr, n, passes, [&](const V &v) { return static_cast<U>(key(v)) - bias; });
}

template<is_iterable_container T, typename KeyFn>
void
__radix_int(T &arr, KeyFn key)
{
  __radix_range<typename T::value_type>(arr, arr.size(), key);
}

template<is_iterable_container T>
  requires micron::is_integral_v<typename T::value_type>
void
radix(T &arr)
{
  __radix_int(arr, [](const auto &e) { return e; });
}

template<is_iterable_container T, typename KeyFn>
  requires(is_integral_key_fn<KeyFn, T> && micron::is_trivially_copyable_v<typename T::value_type>)
void
radix(T &arr, KeyFn key)
{
  __radix_int(arr, key);
}

template<is_iterable_container T>
  requires micron::is_integral_v<typename T::value_type>
void
radix(typename T::iterator start, typename T::iterator end)
{
  if ( end > start ) __radix_range<typename T::value_type>(start, static_cast<usize>(end - start), [](const auto &v) { return v; });
}

template<is_iterable_container T>
  requires(micron::is_floating_point_v<typename T::value_type>
           && (sizeof(typename T::value_type) == 4 || sizeof(typename T::value_type) == 8))
void
fradix(T &arr)
{
  using V = typename T::value_type;
  using U = micron::__conditional_t<sizeof(V) == 4, u32, u64>;
  constexpr i64 W = static_cast<i64>(sizeof(V));
  constexpr i64 TOP = W * 8 - 1;
  const U signbit = static_cast<U>(1) << TOP;

  const usize n = arr.size();
  if ( n < 2 ) return;

  __sort_scratch<U> kbuf(n), tbuf(n);
  U *keys = kbuf.get();
  U *tmp = tbuf.get();

  for ( usize i = 0; i < n; ++i ) {
    U u = 0;
    micron::bytecpy(&u, &arr[i], W);                                 // bit-pun float -> unsigned
    keys[i] = u ^ ((static_cast<U>(0) - (u >> TOP)) | signbit);      // order-preserving forward transform
  }

  for ( i64 b = 0; b < W; ++b ) {
    usize cnt[256] = {};
    for ( usize i = 0; i < n; ++i ) cnt[static_cast<byte>(keys[i] >> (b * 8))]++;
    for ( i32 i = 1; i < 256; ++i ) cnt[i] += cnt[i - 1];
    for ( usize i = n; i-- > 0; ) tmp[--cnt[static_cast<byte>(keys[i] >> (b * 8))]] = keys[i];
    U *swap = keys;
    keys = tmp;
    tmp = swap;
  }

  for ( usize i = 0; i < n; ++i ) {
    U u = keys[i] ^ (((keys[i] >> TOP) - static_cast<U>(1)) | signbit);      // inverse transform
    micron::bytecpy(&arr[i], &u, W);                                         // bit-pun back to float
  }
}

template<is_iterable_container T, typename KeyFn>
  requires(is_floating_key_fn<KeyFn, T> && micron::is_trivially_copyable_v<typename T::value_type>)
void
fradix(T &arr, KeyFn key)
{
  using V = micron::remove_cvref_t<decltype(key(arr[0]))>;
  using E = typename T::value_type;
  const usize n = arr.size();
  if ( n < 2 ) return;
  if constexpr ( sizeof(V) == 4 || sizeof(V) == 8 ) {
    using U = micron::conditional_t<sizeof(V) == 4, u32, u64>;
    constexpr usize top = sizeof(U) * 8 - 1;
    __radix_bytes<E>(arr, n, sizeof(V), [&](const E &v) {
      const U bits = __builtin_bit_cast(U, key(v));
      return bits ^ ((U{ 0 } - (bits >> top)) | (U{ 1 } << top));
    });
  } else {
    // Extended floating formats may have padding and explicit integer bits.
    // Order indices by value and apply the stable permutation to the records.
    __sort_scratch<usize> order(n);
    for ( usize i = 0; i < n; ++i ) order.p[i] = i;
    __merge_sort(order.get(), 0, static_cast<max_t>(n) - 1, [&](usize a, usize b) { return key(arr[a]) < key(arr[b]); });
    __sort_scratch<__sort_slot<E>> tmp(n);
    for ( usize i = 0; i < n; ++i ) tmp.p[i].put(arr[order.p[i]]);
    for ( usize i = 0; i < n; ++i ) arr[i] = tmp.p[i].value;
  }
}

};      // namespace sort
};      // namespace micron
