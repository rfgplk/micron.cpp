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
enum class fold : u32 { sum, product, dot };
enum class average : u32 { arithmetic, geometric, harmonic };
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

enum { SUM, PRODUCT, DOT };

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
      for (uint k = 0; k < 4; ++k) acc = combine(acc, (Acc)a[k] * (Acc)b[k], op);
    }
    for (; i < n; ++i) {
      Acc v = (Acc)x[i];
      if (op == DOT) v *= (Acc)y[i];
      acc = combine(acc, v, op);
    }
  }
  MC_FOLD(Acc, combine);
  if (get_num_groups(0) == 1) acc = combine(init, acc, op);
  out[get_group_id(0)] = acc;
}

#if MC_FLOAT
enum { ARITHMETIC, GEOMETRIC, HARMONIC };
typedef struct { long power; T value; } Mean;

// NOTE: decompose stored bits before arithmetic so even a subnormal starts with a normal significand
inline Mean mean_term(T x, uint op) {
  const int fraction = MC_BITS == 32 ? 23 : 52, bias = MC_BITS == 32 ? 127 : 1023;
  const K sign = (K)1 << (MC_BITS - 1), mask = ((K)1 << fraction) - 1;
  K raw = MC_REPR(x), mag = raw & (sign - 1);
  if (!mag || mag >= MC_INF_KEY)
    return (Mean){0, op == GEOMETRIC ? log2(x) : op == HARMONIC ? (T)1 / x : x};
  int power = (int)(mag >> fraction) - bias;
  if (power == -bias) {
    int shift = (int)clz(mag) - (MC_BITS - 1 - fraction);
    mag <<= shift;
    power += 1 - shift;
  }
  K bits = (raw & sign) | ((K)bias << fraction) | (mag & mask);
#if MC_BITS == 32
  T m = as_float(bits);
#else
  T m = as_double(bits);
#endif
  if (op == GEOMETRIC) return (Mean){power, log2(m)};
  if (op == HARMONIC) return (Mean){-power, (T)1 / m};
  return (Mean){power, m};
}

// NOTE: align sums to the larger power before adding. Logarithms can add the exponents exactly.
inline Mean add_mean(Mean a, Mean b, uint op) {
  if (op == GEOMETRIC) return (Mean){a.power + b.power, a.value + b.value};
  if (!isfinite(a.value) || !isfinite(b.value)) return (Mean){0, a.value + b.value};
  if (!a.value) return b;
  if (!b.value) return a;
  if (a.power < b.power) { Mean t = a; a = b; b = t; }
  a.value += a.power == b.power ? b.value : ldexp(b.value, (int)(b.power - a.power));
  return a;
}

kernel void mc_means(global const Mean *partials, global Mean *out, uint n, uint total, global const T *x, uint op) {
  Mean acc = {0, 0};
  for (uint i = get_global_id(0); i < n; i += get_global_size(0)) {
    Mean item = n == total ? mean_term(x[i], op) : partials[i];
    acc = add_mean(acc, item, op);
  }
  MC_FOLD(Mean, add_mean);
  if (get_num_groups(0) == 1 && op == GEOMETRIC) {
    long whole = acc.power / (long)total;
    acc.value = exp2((acc.value + (T)(acc.power - whole * total)) / total);
    acc.power = whole;
  }
  out[get_group_id(0)] = acc;
}
#endif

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
#if MC_FLOAT
  K left = order(MC_REPR(a.value)), right = order(MC_REPR(b.value));
  if (left == PAD) return a.pos ? b : a;
  if (right == PAD) return b.pos ? a : b;
#else
  K left = a.value, right = b.value;
#endif
  if (left == right) return a.pos < b.pos ? a : b;
  return ((left > right) == largest) ? a : b;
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
    case MISMATCH: return mc_test(v, y[i], 1);
    case ADJACENT: return i + 1 < n && mc_test(v, x[i + 1], 0);
    case UNSORTED: {
      global const K *keys = (global const K *)x;
      return i + 1 < n && order(keys[i]) > order(keys[i + 1]);
    }
    case SEARCH:
      if (length > n - i || mc_test(v, y[0], 1)) return 0;
      for (uint j = 1; j < length; ++j) if (mc_test(x[i + j], y[j], 1)) return 0;
      return 1;
    case REPEAT:
      if (length > n - i || mc_test(v, value, 1) || (i && mc_test(x[i - 1], value, 0))) return 0;
      for (uint j = 1; j < length; ++j) if (mc_test(x[i + j], value, 1)) return 0;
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
          int hit = op == MISMATCH ? mc_test(a[k], b[k], 1) : mc_test(a[k], b[k], pred & 7) != (pred >> 3);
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

template<average Op, element T, usize W, class R>
[[nodiscard]] i32
floating_mean(plan<T, W> &p, const buffer<T> &in, usize n, R &result) noexcept
{
  if ( !n ) {
    result = {};
    return 0;
  }
  if ( i32 e = p.read(n, in) ) return e;

  struct alignas(8) {
    i64 power;
    T value;
  } state{};

  static_assert(sizeof(state) == 16 && __builtin_offsetof(decltype(state), value) == 8);
  if ( i32 e = dispatch<sizeof(state)>(p, "mc_means", n, state, in.storage(), static_cast<u32>(Op)) ) return e;
  long double value = state.value;
  if constexpr ( Op == average::arithmetic ) value /= n;
  if constexpr ( Op == average::harmonic ) {
    value = n / value;
    state.power = -state.power;
  }
  // NOTE: split the exponent into two normal factors even when long double has binary64 range
  const auto factor = [](i64 power) { return __builtin_bit_cast(double, u64(1023 + power) << 52); };
  long double scaled = value * factor(state.power / 2) * factor(state.power - state.power / 2);
  constexpr long double limit = numeric_limits<T>::max();
  // NOTE: finite means can round up to the next power of two. Signed reciprocal cancellation can overflow legitimately.
  if ( __builtin_isfinite(value) && (Op != average::harmonic || __builtin_fabsl(value) <= 2) )
    scaled = scaled > limit ? limit : scaled < -limit ? -limit : scaled;
  result = static_cast<R>(scaled);
  return 0;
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
  if constexpr ( is_floating_point_v<T> )
    return __numeric::floating_mean<__numeric::average::arithmetic>(p, in, n, result);
  else if constexpr ( sizeof(T) == 8 ) {
    if ( i32 e = p.read(n, in) ) return e;
    u64 words[2]{};
    if ( i32 e = __numeric::dispatch<sizeof(words)>(p, "mc_words", n, words, in.storage()) ) return e;
    const bool negative = is_signed_v<T> && (words[1] >> 63);
    if ( negative ) {
      words[0] = -words[0];
      words[1] = ~words[1] + !words[0];
    }
    using F = conditional_t<(sizeof(R) < sizeof(float)), float, R>;
    const F magnitude = static_cast<F>(words[1]) * F(0x1p64) + static_cast<F>(words[0]);
    result = static_cast<R>((negative ? -magnitude : magnitude) / static_cast<F>(n));
  } else {
    accumulator_t<T> total{};
    if ( i32 e = sum(p, in, n, total) ) return e;
    using F = conditional_t<(sizeof(R) < sizeof(float)), float, R>;
    result = static_cast<R>(static_cast<F>(total) / static_cast<F>(n));
  }
  return 0;
}

template<element T, usize W>
  requires micron::is_floating_point_v<T>
[[nodiscard]] i32
geomean(plan<T, W> &p, const buffer<T> &in, usize n, T &result) noexcept
{
  return __numeric::floating_mean<__numeric::average::geometric>(p, in, n, result);
}

template<element T, usize W>
  requires micron::is_floating_point_v<T>
[[nodiscard]] i32
harmonicmean(plan<T, W> &p, const buffer<T> &in, usize n, T &result) noexcept
{
  return __numeric::floating_mean<__numeric::average::harmonic>(p, in, n, result);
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
