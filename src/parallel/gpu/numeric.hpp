//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "order.hpp"

namespace micron::parallel::gpu
{
template<element T>
using accumulator_t = micron::conditional_t<micron::is_floating_point_v<T>, T, micron::conditional_t<micron::is_signed_v<T>, i64, u64>>;

enum class reduction : u32 { sum, product };

namespace __numeric
{
enum class fold : u32 { sum, product, dot, geometric, harmonic, scaled };
enum class query : u32 { first, last, count, mismatch, adjacent, unsorted, search, repeat };

// NOTE: the first pass stripes input across lanes and the final pass folds only the partials
// NOTE: unsigned arithmetic gives integer reductions a defined wraparound
inline constexpr auto source = __kernel_text(__order::keys, fixed_string(R"(
#define MC_FOLD(type, join)                                         \
  local type tile[W];                                               \
  uint lane = get_local_id(0);                                      \
  tile[lane] = acc;                                                 \
  for (uint step = W / 2; step; step >>= 1) {                       \
    barrier(CLK_LOCAL_MEM_FENCE);                                   \
    if (lane < step) {                                              \
      acc = join(acc, tile[lane + step], op);                       \
      tile[lane] = acc;                                             \
    }                                                               \
  }                                                                 \
  if (lane) return

#if MC_FLOAT
typedef T Acc;
#else
typedef ulong Acc;
#endif

enum { SUM, PRODUCT, DOT, GEOMETRIC, HARMONIC, SCALED };

inline Acc combine(Acc a, Acc b, uint op) {
  return op == PRODUCT ? a * b : a + b;
}

kernel void mc_numeric(global const Acc *partials, global Acc *out, uint n, uint total,
                       global const T *x, global const T *y, uint op, Acc init) {
  uint stride = get_global_size(0);
  Acc acc = op == PRODUCT;
  if (n != total) {
    for (uint i = get_local_id(0); i < n; i += W) acc = combine(acc, partials[i], op);
  } else {
    uint i = get_global_id(0) * 4;
    for (; i + 4 <= n; i += stride * 4) {
      T4 a = vload4(0, x + i);
      T4 b = op == DOT ? vload4(0, y + i) : (T4)1;
#if MC_FLOAT
      if (op == GEOMETRIC) a = log(a);
      else if (op == HARMONIC) a = (T4)1 / a;
      else if (op == SCALED) a *= (T)0x1p-32f;
#endif
      for (uint k = 0; k < 4; ++k) acc = combine(acc, (Acc)a[k] * (Acc)b[k], op);
    }
    for (; i < n; ++i) {
      Acc v = (Acc)x[i];
      if (op == DOT) v *= (Acc)y[i];
#if MC_FLOAT
      else if (op == GEOMETRIC) v = log(v);
      else if (op == HARMONIC) v = (T)1 / v;
      else if (op == SCALED) v *= (T)0x1p-32f;
#endif
      acc = combine(acc, v, op);
    }
  }
  MC_FOLD(Acc, combine);
  if (get_num_groups(0) == 1) {
    acc = combine(init, acc, op);
#if MC_FLOAT
    if (op == GEOMETRIC) acc = exp(acc / total);
    if (op == HARMONIC) acc = total / acc;
#endif
  }
  out[get_group_id(0)] = acc;
}

#if !MC_FLOAT && MC_BITS == 64
// NOTE: a 64 bit input and at most 31 bits of count fit in two words
inline ulong2 add_words(ulong2 a, ulong2 b, uint op) {
  ulong lo = a.x + b.x;
  return (ulong2)(lo, a.y + b.y + (lo < a.x));
}

kernel void mc_words(global const ulong2 *partials, global ulong2 *out, uint n, uint total, global const T *x) {
  uint op = 0;
  ulong2 acc = (ulong2)0;
  for (uint i = get_global_id(0); i < n; i += get_global_size(0)) {
    if (n != total) acc = add_words(acc, partials[i], op);
    else {
      T v = x[i];
      acc = add_words(acc, (ulong2)((ulong)v, MC_SIGNED && v < 0 ? ULONG_MAX : 0UL), op);
    }
  }
  MC_FOLD(ulong2, add_words);
  out[get_group_id(0)] = acc;
}
#endif

typedef struct { T value; uint pos; } Candidate;

inline Candidate select_at(Candidate a, Candidate b, uint largest) {
  if (b.pos == UINT_MAX) return a;
  if (a.pos == UINT_MAX) return b;
  if (a.value == b.value) return a.pos < b.pos ? a : b;
#if MC_FLOAT
  if (isnan(a.value)) return a.pos ? b : a;
  if (isnan(b.value)) return b.pos ? a : b;
#endif
  return ((a.value > b.value) == largest) ? a : b;
}

kernel void mc_extreme(global const Candidate *partials, global Candidate *out, uint n, uint total,
                       global const T *x, uint op) {
  Candidate acc = {0, UINT_MAX};
  if (n != total) {
    for (uint i = get_local_id(0); i < n; i += W) acc = select_at(acc, partials[i], op);
  } else {
    uint i = get_global_id(0) * 4;
    for (; i + 4 <= n; i += get_global_size(0) * 4) {
      T4 a = vload4(0, x + i);
      for (uint k = 0; k < 4; ++k) acc = select_at(acc, (Candidate){a[k], i + k}, op);
    }
    for (; i < n; ++i) acc = select_at(acc, (Candidate){x[i], i}, op);
  }
  MC_FOLD(Candidate, select_at);
  out[get_group_id(0)] = acc;
}

enum { FIRST, LAST, COUNT, MISMATCH, ADJACENT, UNSORTED, SEARCH, REPEAT };

inline uint merge_hits(uint a, uint b, uint op) {
  return op == COUNT ? a + b : min(a, b);
}

inline int matches(global const T *x, global const T *y, uint i, uint n, uint op,
                   T value, uint pred, uint length) {
  T v = x[i];
  switch (op) {
    case MISMATCH: return v != y[i];
    case ADJACENT: return i + 1 < n && v == x[i + 1];
    case UNSORTED: {
      global const K *keys = (global const K *)x;
      return i + 1 < n && order(keys[i]) > order(keys[i + 1]);
    }
    case SEARCH:
      if (length > n - i || v != y[0]) return 0;
      for (uint j = 1; j < length; ++j) if (x[i + j] != y[j]) return 0;
      return 1;
    case REPEAT:
      if (length > n - i || v != value || (i && x[i - 1] == value)) return 0;
      for (uint j = 1; j < length; ++j) if (x[i + j] != value) return 0;
      return 1;
    default: return mc_test(v, value, pred & 7) != (pred >> 3);
  }
}

kernel void mc_hits(global const uint *partials, global uint *out, uint n, uint total,
                    global const T *x, global const T *y, uint op, T value, uint pred, uint length) {
  uint acc = op == COUNT ? 0 : total;
  if (n != total) {
    for (uint i = get_local_id(0); i < n; i += W) acc = merge_hits(acc, partials[i], op);
  } else {
    uint i = get_global_id(0), stride = get_global_size(0);
    if (op <= MISMATCH) {
      i *= 4;
      for (; i + 4 <= n; i += stride * 4) {
        // NOTE: reverse the lanes as well as the blocks for a last match
        T4 a = op == LAST ? vload4(0, x + n - i - 4).wzyx : vload4(0, x + i);
        T4 b = op == MISMATCH ? vload4(0, y + i) : (T4)value;
        for (uint k = 0; k < 4; ++k) {
          int hit = op == MISMATCH ? a[k] != b[k] : mc_test(a[k], b[k], pred & 7) != (pred >> 3);
          if (op == COUNT) acc += hit;
          else if (hit) acc = min(acc, i + k);
        }
        if (op != COUNT && acc != total) break;
      }
      stride = 1;
    }
    for (; i < n && (op == COUNT || acc == total); i += stride) {
      uint at = op == LAST ? n - 1 - i : i;
      if (matches(x, y, at, n, op, value, pred, length)) {
        if (op == COUNT) ++acc;
        else acc = i;
      }
    }
  }
  MC_FOLD(uint, merge_hits);
  if (get_num_groups(0) == 1 && op == LAST && acc != total) acc = total - 1 - acc;
  out[get_group_id(0)] = acc;
}
)"));

// NOTE: keep the final fold short until each lane has more than sixteen input values
template<usize Stride, usize Offset = 0, element T, usize W, class R, class... Args>
[[nodiscard]] i32
dispatch(plan<T, W> &p, const char *entry, usize n, R &result, const Args &...args) noexcept
{
  constexpr usize items = 4 * W;
  const usize blocks = n <= 8 * W ? 1 : 1 + (n - 1) / items;
  const usize limit = n <= 512 * W * 16 ? 512 : 1024;
  const usize groups = blocks < limit ? blocks : limit;
  if ( i32 e = p.reserve(groups * Stride, groups > 1 ? Stride : 0) ) return e;
  auto pass = [&](bool final, usize work, usize count) {
    return p.template launch<source>(entry, work, p.scratch(), p.scratch(final), static_cast<u32>(count), static_cast<u32>(n), args...);
  };
  if ( i32 e = pass(false, groups * W, n) ) return e;
  if ( groups > 1 )
    if ( i32 e = pass(true, W, groups) ) return e;
  return p.device().read(p.scratch(groups > 1), &result, sizeof(R), Offset);
}

template<fold Op, element T, usize W>
[[nodiscard]] i32
compute(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, usize n, accumulator_t<T> init, accumulator_t<T> &result) noexcept
{
  if ( !n ) {
    result = init;
    return 0;
  }
  if ( i32 e = p.read(n, x, y) ) return e;
  return dispatch<sizeof(init)>(p, "mc_numeric", n, result, x.storage(), y.storage(), static_cast<u32>(Op), init);
}

template<bool Largest, bool Index, element T, usize W>
[[nodiscard]] i32
extreme(plan<T, W> &p, const buffer<T> &in, usize n, micron::conditional_t<Index, usize, T> &result) noexcept
{
  if ( !n ) {
    result = {};
    return 0;
  }
  if ( i32 e = p.read(n, in) ) return e;
  micron::conditional_t<Index, u32, T> scalar{};
  if ( i32 e = dispatch<2 * sizeof(T), Index ? sizeof(T) : 0>(p, "mc_extreme", n, scalar, in.storage(), static_cast<u32>(Largest)) )
    return e;
  result = scalar;
  return 0;
}

template<query Op, predicate P = predicate::eq, bool Invert = false, element T, usize W>
[[nodiscard]] i32
hits(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, usize n, usize &result, __value_t<T> value = {}, usize length = 0) noexcept
{
  if ( !n ) {
    result = 0;
    return 0;
  }
  if ( i32 e = p.read(n, x) ) return e;
  if constexpr ( Op == query::mismatch )
    if ( i32 e = p.read(n, y) ) return e;
  if constexpr ( Op == query::repeat || Op == query::search ) {
    if ( !length || length > n ) {
      result = length ? n : 0;
      return 0;
    }
    if constexpr ( Op == query::search )
      if ( i32 e = p.read(length, y) ) return e;
  }
  constexpr u32 pred = static_cast<u32>(P) | (Invert ? 8u : 0u);
  u32 scalar{};
  if ( i32 e = dispatch<sizeof(u32)>(p, "mc_hits", n, scalar, x.storage(), y.storage(), static_cast<u32>(Op), value, pred,
                                     static_cast<u32>(length)) )
    return e;
  result = scalar;
  return 0;
}
}      // namespace __numeric

template<reduction R, element T, usize W>
[[nodiscard]] i32
reduce(plan<T, W> &p, const buffer<T> &in, usize n, accumulator_t<T> init, accumulator_t<T> &result) noexcept
{
  constexpr auto op = R == reduction::sum ? __numeric::fold::sum : __numeric::fold::product;
  return __numeric::compute<op>(p, in, in, n, init, result);
}

template<element T, usize W>
[[nodiscard]] i32
sum(plan<T, W> &p, const buffer<T> &in, usize n, accumulator_t<T> &result) noexcept
{
  return reduce<reduction::sum>(p, in, n, 0, result);
}

template<element T, usize W>
[[nodiscard]] i32
inner_product(plan<T, W> &p, const buffer<T> &in, const buffer<T> &rhs, usize n, accumulator_t<T> init, accumulator_t<T> &result) noexcept
{
  return __numeric::compute<__numeric::fold::dot>(p, in, rhs, n, init, result);
}

template<element T, usize W, class R>
  requires micron::is_floating_point_v<R>
[[nodiscard]] i32
mean(plan<T, W> &p, const buffer<T> &in, usize n, R &result) noexcept
{
  if ( !n ) {
    result = {};
    return 0;
  }
  if constexpr ( is_integral_v<T> && sizeof(T) == 8 ) {
    if ( i32 e = p.read(n, in) ) return e;
    u64 words[2]{};
    if ( i32 e = __numeric::dispatch<sizeof(words)>(p, "mc_words", n, words, in.storage()) ) return e;
    const bool negative = is_signed_v<T> && (words[1] >> 63);
    if ( negative ) {
      words[0] = -words[0];
      words[1] = ~words[1] + !words[0];
    }
    const R magnitude = static_cast<R>(words[1]) * R(0x1p64) + static_cast<R>(words[0]);
    result = (negative ? -magnitude : magnitude) / static_cast<R>(n);
  } else {
    accumulator_t<T> total{};
    if ( i32 e = sum(p, in, n, total) ) return e;
    if constexpr ( is_floating_point_v<T> ) {
      // NOTE: retry overflow at a power of two below the reciprocal of the largest count
      if ( !__builtin_isfinite(total) ) {
        if ( i32 e = __numeric::compute<__numeric::fold::scaled>(p, in, in, n, 0, total) ) return e;
        const long double avg = static_cast<long double>(total) * 0x1p32L / n;
        constexpr long double limit = numeric_limits<T>::max();
        result = static_cast<R>(__builtin_isfinite(total) ? (avg > limit ? limit : avg < -limit ? -limit : avg) : avg);
        return 0;
      }
    }
    if constexpr ( is_floating_point_v<T> && sizeof(T) > sizeof(R) )
      result = static_cast<R>(total / static_cast<T>(n));
    else
      result = static_cast<R>(total) / static_cast<R>(n);
  }
  return 0;
}

template<element T, usize W>
  requires micron::is_floating_point_v<T>
[[nodiscard]] i32
geomean(plan<T, W> &p, const buffer<T> &in, usize n, T &result) noexcept
{
  return __numeric::compute<__numeric::fold::geometric>(p, in, in, n, 0, result);
}

template<element T, usize W>
  requires micron::is_floating_point_v<T>
[[nodiscard]] i32
harmonicmean(plan<T, W> &p, const buffer<T> &in, usize n, T &result) noexcept
{
  return __numeric::compute<__numeric::fold::harmonic>(p, in, in, n, 0, result);
}

template<element T, usize W>
[[nodiscard]] i32
min(plan<T, W> &p, const buffer<T> &in, usize n, T &result) noexcept
{
  return __numeric::extreme<false, false>(p, in, n, result);
}

template<element T, usize W>
[[nodiscard]] i32
min_at(plan<T, W> &p, const buffer<T> &in, usize n, usize &result) noexcept
{
  return __numeric::extreme<false, true>(p, in, n, result);
}

template<element T, usize W>
[[nodiscard]] i32
max(plan<T, W> &p, const buffer<T> &in, usize n, T &result) noexcept
{
  return __numeric::extreme<true, false>(p, in, n, result);
}

template<element T, usize W>
[[nodiscard]] i32
max_at(plan<T, W> &p, const buffer<T> &in, usize n, usize &result) noexcept
{
  return __numeric::extreme<true, true>(p, in, n, result);
}

template<predicate P, element T, usize W>
[[nodiscard]] i32
count_if(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, usize &result) noexcept
{
  return __numeric::hits<__numeric::query::count, P>(p, in, in, n, result, value);
}

template<element T, usize W>
[[nodiscard]] i32
count(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, usize &result) noexcept
{
  return count_if<predicate::eq>(p, in, n, value, result);
}

template<predicate P, element T, usize W>
[[nodiscard]] i32
find_if(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, usize &result) noexcept
{
  return __numeric::hits<__numeric::query::first, P>(p, in, in, n, result, value);
}

template<predicate P, element T, usize W>
[[nodiscard]] i32
find_if_not(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, usize &result) noexcept
{
  return __numeric::hits<__numeric::query::first, P, true>(p, in, in, n, result, value);
}

template<element T, usize W>
[[nodiscard]] i32
find(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, usize &result) noexcept
{
  return find_if<predicate::eq>(p, in, n, value, result);
}

template<predicate P, element T, usize W>
[[nodiscard]] i32
find_last_if(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, usize &result) noexcept
{
  return __numeric::hits<__numeric::query::last, P>(p, in, in, n, result, value);
}

template<predicate P, element T, usize W>
[[nodiscard]] i32
find_last_if_not(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, usize &result) noexcept
{
  return __numeric::hits<__numeric::query::last, P, true>(p, in, in, n, result, value);
}

template<element T, usize W>
[[nodiscard]] i32
find_last(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, usize &result) noexcept
{
  return find_last_if<predicate::eq>(p, in, n, value, result);
}

template<predicate P, element T, usize W>
[[nodiscard]] i32
any_of(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, bool &result) noexcept
{
  usize index{};
  if ( i32 e = find_if<P>(p, in, n, value, index) ) return e;
  result = index != n;
  return 0;
}

template<predicate P, element T, usize W>
[[nodiscard]] i32
all_of(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, bool &result) noexcept
{
  usize index{};
  if ( i32 e = find_if_not<P>(p, in, n, value, index) ) return e;
  result = index == n;
  return 0;
}

template<predicate P, element T, usize W>
[[nodiscard]] i32
none_of(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, bool &result) noexcept
{
  usize index{};
  if ( i32 e = find_if<P>(p, in, n, value, index) ) return e;
  result = index == n;
  return 0;
}

template<element T, usize W>
[[nodiscard]] i32
contains(plan<T, W> &p, const buffer<T> &in, usize n, __value_t<T> value, bool &result) noexcept
{
  return any_of<predicate::eq>(p, in, n, value, result);
}

template<element T, usize W>
[[nodiscard]] i32
mismatch(plan<T, W> &p, const buffer<T> &in, const buffer<T> &rhs, usize n, usize &result) noexcept
{
  return __numeric::hits<__numeric::query::mismatch>(p, in, rhs, n, result);
}

template<element T, usize W>
[[nodiscard]] i32
equal(plan<T, W> &p, const buffer<T> &in, const buffer<T> &rhs, usize n, bool &result) noexcept
{
  usize index{};
  if ( i32 e = mismatch(p, in, rhs, n, index) ) return e;
  result = index == n;
  return 0;
}

template<element T, usize W>
[[nodiscard]] i32
adjacent_find(plan<T, W> &p, const buffer<T> &in, usize n, usize &result) noexcept
{
  return __numeric::hits<__numeric::query::adjacent>(p, in, in, n, result);
}

template<element T, usize W>
[[nodiscard]] i32
is_sorted(plan<T, W> &p, const buffer<T> &in, usize n, bool &result) noexcept
{
  usize index{};
  if ( i32 e = __numeric::hits<__numeric::query::unsorted>(p, in, in, n, index) ) return e;
  result = index == n;
  return 0;
}

template<element T, usize W>
[[nodiscard]] i32
search(plan<T, W> &p, const buffer<T> &in, const buffer<T> &rhs, usize n, usize length, usize &result) noexcept
{
  return __numeric::hits<__numeric::query::search>(p, in, rhs, n, result, {}, length);
}

template<element T, usize W>
[[nodiscard]] i32
search_n(plan<T, W> &p, const buffer<T> &in, usize n, usize length, __value_t<T> value, usize &result) noexcept
{
  return __numeric::hits<__numeric::query::repeat>(p, in, in, n, result, value, length);
}
}      // namespace micron::parallel::gpu
