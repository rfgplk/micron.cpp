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
namespace __sets
{
enum class operation : u32 { unite, intersect, difference, symmetric };

inline constexpr auto source = __kernel_text(__order::keys, fixed_string(R"(
#define V uint
#define OFFSET mc_offset
)"),
                                             __scan::__offset, fixed_string(R"(
#undef V
#undef OFFSET

// NOTE: exponential search keeps short equal runs cheap at tile boundaries
inline uint occurrence(global const K *x, uint i, K key) {
  uint step = 1;
  while (step <= i && order(x[i - step]) == key) step <<= 1;
  uint lo = step >> 1, hi = min(step - 1, i);
  while (lo < hi) {
    uint m = (lo + hi + 1) >> 1;
    if (order(x[i - m]) == key) lo = m;
    else hi = m - 1;
  }
  return lo;
}

kernel void mc_includes(global const K *a, global const K *b, uint na, uint nb, global uint *ok) {
  uint j = get_global_id(0);
  if (j >= nb) return;
  K key = order(b[j]);
  if (j + 1 < nb && order(b[j + 1]) == key) return;
  uint lo = 0, hi = na;
  while (lo < hi) {
    uint mid = (lo + hi) >> 1;
    if (order(a[mid]) < key) lo = mid + 1;
    else hi = mid;
  }
  uint i = lo + occurrence(b, j, key);
  if (i >= na || order(a[i]) != key) atomic_and(ok, 0u);
}

kernel void mc_merge_tags(global const K *a, global const uint *ta, global const K *b, global const uint *tb,
                          global K *out, global uint *tags, uint na, uint nb) {
  uint d = 4 * get_global_id(0);
  if (d >= na + nb) return;
  uint i = split_runs(a, b, na, nb, d), j = d - i;
  for (uint r = 0; r < 4 && d + r < na + nb; ++r) {
    uint left = i < na && (j == nb || order(a[i]) <= order(b[j]));
    out[d + r] = left ? a[i] : b[j];
    tags[d + r] = left ? ta[i] : tb[j];
    i += left;
    j += 1 - left;
  }
}

// NOTE: pair equal keys by occurrence while retaining the original bits from the left
kernel void mc_sets(global const K *a, global const K *b, global K *tmp, global uint *totals, uint na, uint nb, uint op) {
  local uint banks[2 * W];
  uint d = 4 * get_global_id(0), keep = 0;
  K values[4];
  if (d < na + nb) {
    uint i = split_runs(a, b, na, nb, d), j = d - i;
    for (uint r = 0; r < 4 && d + r < na + nb; ++r) {
      if (i < na && (j == nb || order(a[i]) <= order(b[j]))) {
        K key = order(a[i]);
        uint matched = 0;
        if (op && j < nb && order(b[j]) == key) {
          uint other = j + occurrence(a, i, key);
          matched = other < nb && order(b[other]) == key;
        }
        if (!op || (op == 1 ? matched : !matched)) values[keep++] = a[i];
        ++i;
      } else {
        if (op == 0 || op == 3) {
          K key = order(b[j]);
          uint matched = 0;
          if (i && order(a[i - 1]) == key) {
            uint rank = occurrence(b, j, key);
            matched = rank < i && order(a[i - rank - 1]) == key;
          }
          if (!matched) values[keep++] = b[j];
        }
        ++j;
      }
    }
  }
  uint pos = mc_offset(banks, keep);
  for (uint r = 0; r < keep; ++r) tmp[get_group_id(0) * 4 * W + pos + r] = values[r];
  if (get_local_id(0) == W - 1) totals[get_group_id(0)] = pos + keep;
}

kernel void mc_emit(global const K *tmp, global K *out, global const uint *totals) {
  uint g = get_group_id(0), lane = get_local_id(0);
  uint base = g ? totals[g - 1] : 0;
  for (uint i = lane; base + i < totals[g]; i += W) out[base + i] = tmp[g * 4 * W + i];
}
)"));

// NOTE: both runs share a single allocation even for a shorter output
template<element T>
constexpr bool
fits(usize na, usize nb) noexcept
{
  constexpr usize elements = ~usize{} / sizeof(T);
  constexpr usize limit = elements < max_count ? elements : max_count;
  return na <= limit && nb <= limit - na;
}

template<operation Op>
constexpr usize
capacity(usize na, usize nb) noexcept
{
  if constexpr ( Op == operation::difference ) return na;
  if constexpr ( Op == operation::intersect ) return na < nb ? na : nb;
  return na + nb;
}

template<operation Op, element T, usize W, __order::count_result R>
[[nodiscard]] i32
run(plan<T, W> &p, const buffer<T> &a, const buffer<T> &b, buffer<T> &out, usize na, usize nb, R &count) noexcept
{
  if ( i32 e = p.check(na, a) ) return e;
  if ( i32 e = p.check(nb, b) ) return e;
  if ( !fits<T>(na, nb) ) return cl::invalid_value;
  const usize n = na + nb, limit = capacity<Op>(na, nb);
  if constexpr ( is_same_v<R, buffer<u32>> ) {
    if ( i32 e = p.check(1, count) ) return e;
    if constexpr ( is_same_v<T, u32> )
      if ( &count == &a || &count == &b || &count == &out ) return cl::copy_overlap;
  }
  if ( !limit ) return __order::constant(p, count, 0);
  if ( &out == &a || &out == &b ) return cl::copy_overlap;
  if ( i32 e = p.check(limit, out) ) return e;
  if ( !na || !nb ) {
    if ( i32 e = (na ? a : b).copy_to(p.device(), out, n) ) return e;
    return __order::constant(p, count, u32(n));
  }
  const u32 groups = (n + 4 * W - 1) / (4 * W);
  if ( i32 e = p.reserve((groups + __scan::__space<W>(groups)) * sizeof(u32), groups > 1 ? n * sizeof(T) : 0) ) return e;
  const auto &totals = p.scratch();
  const auto &tmp = groups > 1 ? p.scratch(true) : out.storage();
  if ( i32 e = p.template launch<source>("mc_sets", (n + 3) / 4, a.storage(), b.storage(), tmp, totals, u32(na), u32(nb), u32(Op)) )
    return e;
  if ( groups > 1 ) {
    if ( i32 e = __scan::__level<true>(p, totals, totals, totals, groups, 0, groups, 0u, __scan::__mode::inclusive) ) return e;
    if ( i32 e = p.template launch<source>("mc_emit", (n + 3) / 4, tmp, out.storage(), totals) ) return e;
  }
  return __order::count(p, count, totals, (groups - 1) * sizeof(u32));
}
}      // namespace __sets

#define MC_GPU_SET(name, op)                                                                                                               \
  template<element T, usize W, __order::count_result R>                                                                                    \
  [[nodiscard]] i32 name(plan<T, W> &p, const buffer<T> &a, const buffer<T> &b, buffer<T> &out, usize na, usize nb, R &count) noexcept     \
  {                                                                                                                                        \
    return __sets::run<__sets::operation::op>(p, a, b, out, na, nb, count);                                                                \
  }
MC_GPU_SET(set_union, unite)
MC_GPU_SET(set_intersection, intersect)
MC_GPU_SET(set_difference, difference)
MC_GPU_SET(set_symmetric_difference, symmetric)
#undef MC_GPU_SET

template<element T, usize W>
[[nodiscard]] i32
includes(plan<T, W> &p, const buffer<T> &a, const buffer<T> &b, usize na, usize nb, bool &result) noexcept
{
  if ( i32 e = p.check(na, a) ) return e;
  if ( i32 e = p.check(nb, b) ) return e;
  u32 valid = na >= nb;
  if ( valid && nb && &a != &b ) {
    if ( i32 e = p.reserve(0, sizeof(u32)) ) return e;
    const auto &flag = p.scratch(true);
    if ( i32 e = p.device().fill(flag, valid, sizeof(u32)) ) return e;
    if ( i32 e = p.template launch<__sets::source>("mc_includes", nb, a.storage(), b.storage(), u32(na), u32(nb), flag) ) return e;
    if ( i32 e = p.device().read(flag, &valid, sizeof(u32)) ) return e;
  }
  result = valid != 0;
  return 0;
}

template<element T, usize W>
[[nodiscard]] i32
merge_by_key(plan<T, W> &p, const buffer<T> &a, const buffer<u32> &ta, const buffer<T> &b, const buffer<u32> &tb, buffer<T> &out,
             buffer<u32> &tags, usize na, usize nb) noexcept
{
  if ( !na && !nb ) return 0;
  if ( i32 e = p.check(na, a, ta) ) return e;
  if ( i32 e = p.check(nb, b, tb) ) return e;
  if ( &out == &a || &out == &b || &tags == &ta || &tags == &tb ) return cl::copy_overlap;
  if constexpr ( is_same_v<T, u32> )
    if ( &out == &tags || &out == &ta || &out == &tb || &tags == &a || &tags == &b ) return cl::copy_overlap;
  const usize n = na + nb;
  if ( i32 e = p.check(n, out, tags) ) return e;
  if ( !na || !nb ) {
    if ( i32 e = (na ? a : b).copy_to(p.device(), out, n) ) return e;
    return (na ? ta : tb).copy_to(p.device(), tags, n);
  }
  return p.template launch<__sets::source>("mc_merge_tags", (n + 3) / 4, a.storage(), ta.storage(), b.storage(), tb.storage(),
                                           out.storage(), tags.storage(), u32(na), u32(nb));
}
}      // namespace micron::parallel::gpu
