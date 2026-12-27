//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "scan.hpp"

namespace micron::parallel::gpu
{
namespace __ordered
{
enum class operation : u32 { lower, upper, member, range };

inline constexpr char source[] = R"(
// NOTE: match stable sort for signed zeros subnormals and nan payloads
#if MC_FLOAT
#if MC_BITS == 32
typedef uint Key;
#define INF_BITS 0x7f800000u
#else
typedef ulong Key;
#define INF_BITS 0x7ff0000000000000ul
#endif
inline Key ordered(Key x) {
  Key sign = (Key)1 << (MC_BITS - 1);
  Key mag = x & (sign - 1);
  return mag > INF_BITS ? ~(Key)0 : x & sign ? sign - mag : sign + mag;
}
#else
typedef T Key;
inline Key ordered(Key x) { return x; }
#endif

// NOTE: probe independent keys together to overlap dependent global reads
kernel void mc_bounds(global const Key *data, global const Key *queries, global uint *out, global uint *last,
                      uint n, uint count, uint op) {
  uint i = 4 * get_global_id(0);
  if (i >= count) return;
  Key keys[4];
  uint4 pos = (uint4)0;
  for (uint j = 0; j < 4; ++j) keys[j] = ordered(queries[min(i + j, count - 1)]);
  for (uint step = 1u << (31 - clz(n)); step; step >>= 1) {
    for (uint j = 0; j < 4; ++j) {
      uint at = pos[j] + step;
      Key v = ordered(data[min(at, n) - 1]);
      if (at <= n && (op == 1 ? v <= keys[j] : v < keys[j])) pos[j] = at;
    }
  }
  for (uint j = 0; j < 4; ++j) if (i + j < count) {
    uint lo = pos[j];
    if (op < 2) out[i + j] = lo;
    else {
      int found = lo < n && ordered(data[lo]) == keys[j];
      out[i + j] = op == 2 ? (uint)found : lo;
      if (op == 3) {
        uint hi = lo;
        if (found) {
          // NOTE: bound short duplicate runs before searching their upper endpoint
          uint dist = 1;
          while (lo + dist < n && ordered(data[lo + dist]) == keys[j]) dist <<= 1;
          hi = min(n, lo + dist);
          lo += (dist >> 1) + 1;
          while (lo < hi) {
            uint mid = (lo + hi) >> 1;
            if (ordered(data[mid]) == keys[j]) lo = mid + 1;
            else hi = mid;
          }
        }
        last[i + j] = hi;
      }
    }
  }
}
)";

template<operation Op, element T, usize W>
[[nodiscard]] i32
bounds(plan<T, W> &p, const buffer<T> &data, const buffer<T> &queries, buffer<u32> &out, buffer<u32> &last, usize n, usize count) noexcept
{
  if ( !count ) return 0;
  if ( i32 e = p.check(n, data) ) return e;
  if ( i32 e = p.check(count, queries, out, last) ) return e;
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

template<predicate P, element T, usize W, class R>
  requires(is_same_v<R, usize> || is_same_v<R, buffer<u32>>)
[[nodiscard]] i32
partition_copy(plan<T, W> &p, const buffer<T> &in, buffer<T> &yes, buffer<T> &no, usize n, __value_t<T> value, R &count) noexcept
{
  constexpr bool resident = is_same_v<R, buffer<u32>>;
  if constexpr ( resident ) {
    if ( i32 e = p.check(1, count) ) return e;
    if constexpr ( is_same_v<T, u32> )
      if ( &count == &in || &count == &yes || &count == &no ) return cl::copy_overlap;
  }
  if ( !n ) {
    if constexpr ( resident )
      return p.device().fill(count.storage(), 0u, sizeof(u32));
    else
      count = 0;
    return 0;
  }
  if ( &in == &yes || &in == &no || &yes == &no ) return cl::copy_overlap;
  if ( i32 e = p.check(n, in, yes, no) ) return e;
  constexpr u32 pred = static_cast<u32>(P);
  const u32 length = static_cast<u32>(n), blocks = __scan::__groups<W>(length);
  if ( i32 e = __scan::__tally(p, in, length, value, pred, blocks) ) return e;
  const auto &totals = p.scratch();
  if ( i32 e = p.template launch<__scan::__source>("mc_partition", blocks * W, in.storage(), yes.storage(), no.storage(), totals, length,
                                                   value, pred) )
    return e;
  const usize offset = (blocks - 1) * sizeof(u32);
  if constexpr ( resident )
    return p.device().copy(totals, count.storage(), sizeof(u32), offset);
  else {
    u32 result{};
    if ( i32 e = p.device().read(totals, &result, sizeof(u32), offset) ) return e;
    count = result;
    return 0;
  }
}
}      // namespace micron::parallel::gpu
