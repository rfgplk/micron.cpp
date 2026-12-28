//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "sort.hpp"

namespace micron::parallel::gpu
{
namespace __select
{
enum class mode : u32 { smallest, inplace, largest };

inline constexpr auto source = __kernel_text(__order::keys, fixed_string(R"(
// NOTE: surviving prefixes are packed at the front for the next merge
kernel void mc_select(global const K *src, global K *out, global K *tail,
                      uint n, uint run, uint width, uint retained, uint mode) {
  uint d = 4 * get_global_id(0), preserve = mode == 1;
  uint stride = preserve ? 2 * run : width, end = min(d + 4, preserve ? n : retained);
  while (d < end) {
    uint pair = d / stride, base = pair * 2 * run, rank = d - pair * stride;
    uint count = min(n - base, 2 * run), na = min(count, run), nb = count - na;
    uint pos = rank + (mode >= 2 ? count - min(count, width) : 0);
    global const K *a = src + base, *b = a + na;
    uint i = split_runs(a, b, na, nb, pos), j = pos - i;
    uint stop = min(end, d + stride - rank);
    for (; d < stop; ++d, ++rank) {
      uint left = i < na && (j == nb || order(a[i]) <= order(b[j]));
      K v = left ? a[i] : b[j];
      uint dst = pair * width + rank;
      if (rank < width) out[mode == 3 ? retained - 1 - dst : dst] = v;
      else tail[retained + base - pair * width + rank - width] = v;
      i += left;
      j += 1 - left;
    }
  }
}
)"));

constexpr usize
remaining(usize n, usize run, usize width) noexcept
{
  const usize last = n % (2 * run);
  return n / (2 * run) * width + (last < width ? last : width);
}

template<mode Mode, element T, usize W>
[[nodiscard]] i32
tiles(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, usize k) noexcept
{
  constexpr usize tile = W * 4;
  constexpr u32 largest = Mode == mode::largest;
  auto candidates = [&](usize count) { return remaining(count, tile / 2, k); };
  if ( n > tile ) {
    const usize first = candidates(n);
    if ( i32 e = p.reserve(first * sizeof(T), first > tile ? candidates(first) * sizeof(T) : 0) ) return e;
  }
  const cl::buffer *src = &in.storage();
  for ( bool second = false;; second = !second ) {
    const auto &dst = n <= tile ? out.storage() : p.scratch(second);
    if ( i32 e = p.template launch<__sort_source>("mc_keep_tiles", (n + 3) / 4, *src, dst, u32(n), u32(k), largest) ) return e;
    if ( n <= tile ) return 0;
    n = candidates(n);
    src = &dst;
  }
}

template<mode Mode, element T, usize W>
[[nodiscard]] i32
run(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, usize k) noexcept
{
  constexpr bool preserve = Mode == mode::inplace;
  constexpr usize tile = W * 4;
  if ( k > n ) return cl::invalid_value;
  if ( i32 e = p.read(n, in) ) return e;
  if ( !k ) return 0;
  if constexpr ( preserve ) {
    if ( i32 e = p.write(n, out) ) return e;
    if ( n <= tile || k >= n / 2 ) return sort(p, out, n);
  } else {
    if ( &in == &out ) return cl::copy_overlap;
    if ( i32 e = p.write(k, out) ) return e;
    if ( n == 1 ) return in.copy_to(p.device(), out, 1);
    if ( n <= tile || k <= tile / 8 ) return tiles<Mode>(p, in, out, n, k);
  }

  const usize first = k < 2 * tile ? k : 2 * tile;
  const usize second = n > 2 * tile ? remaining(n, tile, first) : 0;
  if ( i32 e = p.reserve(n * sizeof(T), second * sizeof(T)) ) return e;
  if ( i32 e = p.template launch<__sort_source>("mc_sort_tiles", (n + 3) / 4, in.storage(), p.scratch(), u32(n)) ) return e;

  usize length = tile;
  bool alternate = false;
  for ( ;; ) {
    const bool last = n <= 2 * length;
    const usize width = k < 2 * length ? k : 2 * length;
    const usize retained = remaining(n, length, width);
    const auto &src = p.scratch(alternate);
    const auto &dst = last ? out.storage() : p.scratch(!alternate);
    if ( (!last && width == 2 * length) || (last && Mode == mode::smallest && retained == n) ) {
      if ( i32 e = p.template launch<__sort_source>("mc_merge_runs", (n + 3) / 4, src, src, dst, u32(n), u32(length), 1u) ) return e;
    } else {
      const u32 op = u32(Mode) + (Mode == mode::largest && last);
      if ( i32 e = p.template launch<source>("mc_select", ((preserve ? n : retained) + 3) / 4, src, dst, out.storage(), u32(n), u32(length),
                                             u32(width), u32(retained), op) )
        return e;
    }
    if ( last ) return 0;
    alternate = !alternate;
    n = retained;
    length = width;
  }
}
}      // namespace __select

template<element T, usize W>
[[nodiscard]] i32
partial_sort_copy(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, usize k) noexcept
{
  return __select::run<__select::mode::smallest>(p, in, out, n, k);
}

template<element T, usize W>
[[nodiscard]] i32
top_k(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, usize k) noexcept
{
  return __select::run<__select::mode::largest>(p, in, out, n, k);
}

template<element T, usize W>
[[nodiscard]] i32
partial_sort(plan<T, W> &p, buffer<T> &values, usize n, usize k) noexcept
{
  return __select::run<__select::mode::inplace>(p, values, values, n, k);
}

template<element T, usize W>
[[nodiscard]] i32
nth_element(plan<T, W> &p, buffer<T> &values, usize n, usize k) noexcept
{
  if ( k >= n ) return cl::invalid_value;
  return partial_sort(p, values, n, k + 1);
}

template<element T, usize W>
[[nodiscard]] i32
quickselect(plan<T, W> &p, buffer<T> &values, usize n, usize k, T &result) noexcept
{
  if ( i32 e = nth_element(p, values, n, k) ) return e;
  return values.read(p.device(), &result, 1, k);
}
}      // namespace micron::parallel::gpu
