//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "order.hpp"
#include "scan.hpp"

namespace micron::parallel::gpu
{
namespace __ordered
{
enum class operation : u32 { lower, upper, member, range };

inline constexpr auto source = __kernel_text(__order::keys, fixed_string(R"(
// NOTE: probe independent keys together to overlap dependent global reads
kernel void mc_bounds(global const K *data, global const K *queries, global uint *out, global uint *last,
                      uint n, uint count, uint op) {
  uint i = 4 * get_global_id(0);
  if (i >= count) return;
  K keys[4];
  uint4 pos = (uint4)0;
  for (uint j = 0; j < 4; ++j) keys[j] = order(queries[min(i + j, count - 1)]);
  for (uint step = 1u << (31 - clz(n)); step; step >>= 1) {
    for (uint j = 0; j < 4; ++j) {
      uint at = pos[j] + step;
      K v = order(data[min(at, n) - 1]);
      if (at <= n && (op == 1 ? v <= keys[j] : v < keys[j])) pos[j] = at;
    }
  }
  for (uint j = 0; j < 4; ++j) if (i + j < count) {
    uint lo = pos[j];
    if (op < 2) out[i + j] = lo;
    else {
      int found = lo < n && order(data[lo]) == keys[j];
      out[i + j] = op == 2 ? (uint)found : lo;
      if (op == 3) {
        uint hi = lo;
        if (found) {
          // NOTE: bound short duplicate runs before searching their upper endpoint
          uint dist = 1;
          while (lo + dist < n && order(data[lo + dist]) == keys[j]) dist <<= 1;
          hi = min(n, lo + dist);
          lo += (dist >> 1) + 1;
          while (lo < hi) {
            uint mid = (lo + hi) >> 1;
            if (order(data[mid]) == keys[j]) lo = mid + 1;
            else hi = mid;
          }
        }
        last[i + j] = hi;
      }
    }
  }
}
// NOTE: only the lane straddling the transition needs a binary search
kernel void mc_partition_point(global const T *x, global uint *out, uint n, T value, uint pred) {
  uint stride = (n + W - 1) / W, lo = stride * get_local_id(0), hi = min(n, lo + stride);
  if (lo >= n || (lo && !mc_test(x[lo - 1], value, pred))) return;
  if (mc_test(x[hi - 1], value, pred)) {
    if (hi == n) *out = n;
    return;
  }
  --hi;
  while (lo < hi) {
    uint mid = (lo + hi) >> 1;
    if (mc_test(x[mid], value, pred)) lo = mid + 1;
    else hi = mid;
  }
  *out = lo;
}

kernel void mc_is_partitioned(global const T *x, global uint *out, uint n, T value, uint pred) {
  uint i = get_global_id(0) + 1;
  if (i < n && mc_test(x[i], value, pred) && !mc_test(x[i - 1], value, pred)) atomic_and(out, 0u);
}

// NOTE: pack the comparison into the low bit of the first differing index
kernel void mc_lexical(global const K *a, global const K *b, global uint *out, uint n) {
  uint i = get_global_id(0);
  if (i >= n) return;
  K x = order(a[i]), y = order(b[i]);
  if (x != y) atomic_min(out, 2 * i + (uint)(x < y));
}

)"));

template<operation Op, element T, usize W>
[[nodiscard]] i32
bounds(plan<T, W> &p, const buffer<T> &data, const buffer<T> &queries, buffer<u32> &out, buffer<u32> &last, usize n, usize count) noexcept
{
  if ( !count ) return 0;
  if ( i32 e = p.read(n, data) ) return e;
  if ( i32 e = p.read(count, queries) ) return e;
  if ( i32 e = p.write(count, out, last) ) return e;
  if constexpr ( Op == operation::range )
    if ( &out == &last ) return cl::copy_overlap;
  if constexpr ( is_same_v<T, u32> )
    if ( &out == &data || &out == &queries || &last == &data || &last == &queries ) return cl::copy_overlap;
  if ( !n ) {
    if ( i32 e = p.device().fill(out.storage(), 0u, count * sizeof(u32)) ) return e;
    if constexpr ( Op == operation::range ) return p.device().fill(last.storage(), 0u, count * sizeof(u32));
    return 0;
  }
  return p.template launch<source>("mc_bounds", (count + 3) / 4, data.storage(), queries.storage(), out.storage(), last.storage(),
                                   static_cast<u32>(n), static_cast<u32>(count), static_cast<u32>(Op));
}
}      // namespace __ordered

// NOTE: each result is a zero based position in data or a zero or one membership flag
#define MC_BATCH_BOUNDS(name, op)                                                                                                          \
  template<element T, usize W>                                                                                                             \
  [[nodiscard]] i32 name(plan<T, W> &p, const buffer<T> &data, const buffer<T> &queries, buffer<u32> &out, usize n, usize count) noexcept  \
  {                                                                                                                                        \
    return __ordered::bounds<__ordered::operation::op>(p, data, queries, out, out, n, count);                                              \
  }
MC_BATCH_BOUNDS(lower_bound, lower)
MC_BATCH_BOUNDS(upper_bound, upper)
MC_BATCH_BOUNDS(binary_search, member)
#undef MC_BATCH_BOUNDS

template<element T, usize W>
[[nodiscard]] i32
equal_range(plan<T, W> &p, const buffer<T> &data, const buffer<T> &queries, buffer<u32> &first, buffer<u32> &last, usize n,
            usize count) noexcept
{
  return __ordered::bounds<__ordered::operation::range>(p, data, queries, first, last, n, count);
}

template<predicate P, element T, usize W, __order::count_result R>
[[nodiscard]] i32
partition_copy(plan<T, W> &p, const buffer<T> &in, buffer<T> &yes, buffer<T> &no, usize n, __value_t<T> value, R &count) noexcept
{
  if constexpr ( is_same_v<R, buffer<u32>> ) {
    if ( i32 e = p.write(1, count) ) return e;
    if constexpr ( is_same_v<T, u32> )
      if ( &count == &in || &count == &yes || &count == &no ) return cl::copy_overlap;
  }
  if ( !n ) return __order::constant(p, count, 0);
  if ( &in == &yes || &in == &no || &yes == &no ) return cl::copy_overlap;
  if ( i32 e = p.read(n, in) ) return e;
  if ( i32 e = p.write(n, yes, no) ) return e;
  constexpr u32 pred = static_cast<u32>(P);
  const u32 length = static_cast<u32>(n), blocks = __scan::__groups<W>(length);
  if ( i32 e = __scan::__tally(p, in, length, value, pred, blocks) ) return e;
  const auto &totals = p.scratch();
  if ( i32 e = p.template launch<__scan::__source>("mc_partition", blocks * W, in.storage(), yes.storage(), no.storage(), totals, length,
                                                   value, pred, 0u) )
    return e;
  return __order::count(p, count, totals, (blocks - 1) * sizeof(u32));
}

// NOTE: keep both sides stable and return the split position
template<predicate P, element T, usize W, __order::count_result R>
[[nodiscard]] i32
partition(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, __value_t<T> value, R &count) noexcept
{
  if constexpr ( is_same_v<R, buffer<u32>> ) {
    if ( i32 e = p.write(1, count) ) return e;
    if constexpr ( is_same_v<T, u32> )
      if ( &count == &in || &count == &out ) return cl::copy_overlap;
  }
  if ( !n ) return __order::constant(p, count, 0);
  if ( i32 e = p.read(n, in) ) return e;
  if ( i32 e = p.write(n, out) ) return e;
  constexpr u32 pred = static_cast<u32>(P);
  const u32 length = u32(n), blocks = (length + 4 * W - 1) / (4 * W);
  const bool inplace = &in == &out;
  if ( inplace )
    if ( i32 e = p.reserve(0, n * sizeof(T)) ) return e;
  if ( i32 e = __scan::__tally(p, in, length, value, pred, blocks) ) return e;
  const auto &totals = p.scratch();
  if ( blocks == 1 )
    if ( i32 e = p.template launch<__scan::__source>("mc_tally", W, in.storage(), totals, length, value, pred) ) return e;
  const auto &dst = inplace ? p.scratch(true) : out.storage();
  if ( i32 e = p.template launch<__scan::__source>("mc_partition", blocks * W, in.storage(), dst, dst, totals, length, value, pred, 1u) )
    return e;
  if ( inplace )
    if ( i32 e = p.device().copy(dst, out.storage(), n * sizeof(T)) ) return e;
  return __order::count(p, count, totals, (blocks - 1) * sizeof(u32));
}

template<predicate P, element T, usize W, __order::count_result R>
[[nodiscard]] i32
partition(plan<T, W> &p, buffer<T> &in, usize n, __value_t<T> value, R &count) noexcept
{
  return partition<P>(p, in, in, n, value, count);
}

// NOTE: the input must already be partitioned by the given predicate
template<predicate P, element T, usize W, __order::count_result R>
[[nodiscard]] i32
partition_point(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, R &point) noexcept
{
  constexpr bool resident = is_same_v<R, buffer<u32>>;
  if constexpr ( resident ) {
    if ( i32 e = p.write(1, point) ) return e;
    if constexpr ( is_same_v<T, u32> )
      if ( &point == &in ) return cl::copy_overlap;
  }
  if ( !n ) return __order::constant(p, point, 0);
  if ( i32 e = p.read(n, in) ) return e;
  auto launch = [&](const cl::buffer &out) {
    return p.template launch<__ordered::source>("mc_partition_point", W, in.storage(), out, u32(n), value, u32(P));
  };
  if constexpr ( resident )
    return launch(point.storage());
  else {
    if ( i32 e = p.reserve(0, sizeof(u32)) ) return e;
    if ( i32 e = launch(p.scratch(true)) ) return e;
    return __order::count(p, point, p.scratch(true), 0);
  }
}

template<predicate P, element T, usize W>
[[nodiscard]] i32
is_partitioned(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, bool &result) noexcept
{
  if ( i32 e = p.read(n, in) ) return e;
  u32 valid = 1;
  if ( n > 1 ) {
    if ( i32 e = p.reserve(0, sizeof(u32)) ) return e;
    const auto &flag = p.scratch(true);
    if ( i32 e = p.device().fill(flag, 1u, sizeof(u32)) ) return e;
    if ( i32 e = p.template launch<__ordered::source>("mc_is_partitioned", n - 1, in.storage(), flag, u32(n), value, u32(P)) ) return e;
    if ( i32 e = p.device().read(flag, &valid, sizeof(u32)) ) return e;
  }
  result = valid != 0;
  return 0;
}

template<element T, usize W>
[[nodiscard]] i32
lexicographical_compare(plan<T, W> &p, const buffer<T> &a, const buffer<T> &b, usize na, usize nb, bool &result) noexcept
{
  if ( i32 e = p.read(na, a) ) return e;
  if ( i32 e = p.read(nb, b) ) return e;
  const usize n = na < nb ? na : nb;
  u32 first = ~0u;
  if ( n && &a != &b ) {
    if ( i32 e = p.reserve(0, sizeof(u32)) ) return e;
    const auto &flag = p.scratch(true);
    if ( i32 e = p.device().fill(flag, first, sizeof(u32)) ) return e;
    if ( i32 e = p.template launch<__ordered::source>("mc_lexical", n, a.storage(), b.storage(), flag, u32(n)) ) return e;
    if ( i32 e = p.device().read(flag, &first, sizeof(u32)) ) return e;
  }
  result = first == ~0u ? na < nb : (first & 1u);
  return 0;
}
}      // namespace micron::parallel::gpu
