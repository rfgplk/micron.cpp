//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// numpy style numerical fns

#include "../concepts.hpp"
#include "../types.hpp"
#include "__precision.hpp"
#include "arith.hpp"
#include "generic.hpp"
#include "mk.hpp"

namespace micron
{
namespace math
{

// c[0] constant term, c[N-1] highest order
template<ieee754_floating F>
[[nodiscard, gnu::flatten]] inline constexpr F
polyval(const F *coeffs, usize n, F x) noexcept
{
  if ( n == 0 ) return F(0);
  F r = coeffs[n - 1];
  for ( usize i = n - 1; i-- > 0; ) r = math::fma<F>(r, x, coeffs[i]);
  return r;
}

template<ieee754_floating F>
[[nodiscard, gnu::flatten]] inline constexpr F
horner(const F *coeffs, usize n, F x) noexcept
{
  return polyval<F>(coeffs, n, x);
}

template<is_iterable_container C, ieee754_floating F = typename C::value_type>
[[nodiscard, gnu::flatten]] inline constexpr F
polyval(const C &coeffs, F x) noexcept
{
  return polyval<F>(coeffs.cbegin(), coeffs.size(), x);
}

// out[i] = in[i+1] - in[i]
template<typename T>
[[gnu::flatten]] inline constexpr void
diff(const T *__restrict__ in, usize n, T *__restrict__ out) noexcept
{
  if ( n < 2 ) return;
  for ( usize i = 0; i + 1 < n; ++i ) out[i] = T(in[i + 1] - in[i]);
}

template<is_iterable_container C>
[[gnu::flatten]] inline void
diff(const C &in, C &out) noexcept
{
  if ( in.size() && out.size() < in.size() - 1 ) return;
  diff<typename C::value_type>(in.cbegin(), in.size(), out.begin());
}

// Reassociation would turn the half-scaled differences back into
// overflowing full-width differences.
__micron_math_precise_begin template<ieee754_floating F>
[[gnu::flatten]] inline constexpr void
gradient(const F *__restrict__ y, usize n, F *__restrict__ g) noexcept
{
  if ( n == 0 ) return;
  if ( n == 1 ) {
    g[0] = F(0);
    return;
  }
  g[0] = y[1] - y[0];
  for ( usize i = 1; i + 1 < n; ++i ) {
    const F delta = y[i + 1] - y[i - 1];
    g[i] = ieee::is_finite(delta) ? F(.5) * delta : F(.5) * y[i + 1] - F(.5) * y[i - 1];
  }
  g[n - 1] = y[n - 1] - y[n - 2];
}

template<ieee754_floating F>
[[gnu::flatten]] inline void
gradient(const F *__restrict__ x, const F *__restrict__ y, usize n, F *__restrict__ g) noexcept
{
  if ( n == 0 ) return;
  if ( n == 1 ) {
    g[0] = F(0);
    return;
  }
  const auto slope = [&](usize a, usize b) {
    const F dx = x[b] - x[a], dy = y[b] - y[a];
    if ( ieee::is_finite(dx) && ieee::is_finite(dy) ) return dy / dx;
    return (F(.5) * y[b] - F(.5) * y[a]) / (F(.5) * x[b] - F(.5) * x[a]);
  };
  g[0] = slope(0, 1);
  for ( usize i = 1; i + 1 < n; ++i ) g[i] = slope(i - 1, i + 1);
  g[n - 1] = slope(n - 2, n - 1);
}

template<is_iterable_container C>
  requires ieee754_floating<typename C::value_type>
[[gnu::flatten]] inline void
gradient(const C &y, C &g) noexcept
{
  if ( g.size() < y.size() ) return;
  gradient<typename C::value_type>(y.cbegin(), y.size(), g.begin());
}

template<__impl::real_sample X, __impl::real_sample Y, __impl::writable_sample G>
  requires micron::same_as<micron::remove_const_t<typename X::value_type>, typename G::value_type>
           && micron::same_as<micron::remove_const_t<typename Y::value_type>, typename G::value_type>
[[gnu::flatten]] inline void
gradient(const X &x, const Y &y, G &g) noexcept
{
  if ( x.size() != y.size() || g.size() < x.size() ) return;
  gradient<typename G::value_type>(x.cbegin(), y.cbegin(), x.size(), g.begin());
}

template<ieee754_floating F>
[[nodiscard, gnu::flatten]] inline constexpr F
interp(F xq, const F *x, const F *y, usize n) noexcept
{
  if ( n == 0 ) return F(0);
  if ( n == 1 || xq <= x[0] ) return y[0];
  if ( xq >= x[n - 1] ) return y[n - 1];
  usize lo = 0, hi = n - 1;
  while ( hi - lo > 1 ) {
    const usize mid = lo + (hi - lo) / 2;
    if ( x[mid] <= xq )
      lo = mid;
    else
      hi = mid;
  }
  if ( xq == x[lo] ) return y[lo];
  const F width = x[hi] - x[lo];
  const F left = xq - x[lo], right = x[hi] - xq;
  const bool lower = left <= right;
  const F distance = lower ? left : -right;
  const F offset = ieee::is_finite(width) ? distance / width : (F(.5) * distance) / (F(.5) * x[hi] - F(.5) * x[lo]);
  // Interpolate from the nearer endpoint. A full-span difference can
  // overflow even though the query lies between two finite ordinates.
  const F delta = y[hi] - y[lo];
  const F slope = ieee::is_finite(delta) ? delta : F(.5) * y[hi] - F(.5) * y[lo];
  return math::fma<F>(ieee::is_finite(delta) ? offset : F(2) * offset, slope, lower ? y[lo] : y[hi]);
}

template<is_iterable_container C>
  requires ieee754_floating<typename C::value_type>
[[nodiscard, gnu::flatten]] inline typename C::value_type
interp(typename C::value_type xq, const C &x, const C &y) noexcept
{
  if ( x.size() != y.size() ) return ieee::qnan_v<typename C::value_type>();
  return interp<typename C::value_type>(xq, x.cbegin(), y.cbegin(), x.size());
}

__micron_math_precise_end

    // non FFT based
    template<typename T>
    [[gnu::flatten]] inline constexpr void
    convolve(const T *__restrict__ a, usize n, const T *__restrict__ b, usize k, T *__restrict__ out) noexcept
{
  if ( !n || !k || k > ~usize{ 0 } / sizeof(T) || n > ~usize{ 0 } / sizeof(T) - (k - 1) ) return;
  for ( usize i = 0; i < n + (k - 1); ++i ) {
    T s{ 0 };
    const usize j_lo = (i + 1 > k) ? (i + 1 - k) : 0;
    const usize j_hi = (i + 1 < n) ? (i + 1) : n;
    for ( usize j = j_lo; j < j_hi; ++j ) s = s + a[j] * b[i - j];
    out[i] = s;
  }
}

template<typename T>
[[gnu::flatten]] inline constexpr void
correlate(const T *__restrict__ a, usize n, const T *__restrict__ b, usize k, T *__restrict__ out) noexcept
{
  if ( !n || !k || k > ~usize{ 0 } / sizeof(T) || n > ~usize{ 0 } / sizeof(T) - (k - 1) ) return;
  for ( usize i = 0; i < n + (k - 1); ++i ) {
    T s{ 0 };
    const usize j_lo = (i + 1 > k) ? (i + 1 - k) : 0;
    const usize j_hi = (i + 1 < n) ? (i + 1) : n;
    for ( usize j = j_lo; j < j_hi; ++j ) s = s + a[j] * b[k - 1 - (i - j)];
    out[i] = s;
  }
}

template<is_iterable_container C>
[[gnu::flatten]] inline void
convolve(const C &a, const C &b, C &out) noexcept
{
  if ( !a.size() || !b.size() || out.size() < a.size() || out.size() - a.size() < b.size() - 1 ) return;
  convolve<typename C::value_type>(a.cbegin(), a.size(), b.cbegin(), b.size(), out.begin());
}

template<is_iterable_container C>
[[gnu::flatten]] inline void
correlate(const C &a, const C &b, C &out) noexcept
{
  if ( !a.size() || !b.size() || out.size() < a.size() || out.size() - a.size() < b.size() - 1 ) return;
  correlate<typename C::value_type>(a.cbegin(), a.size(), b.cbegin(), b.size(), out.begin());
}

template<typename T>
  requires(micron::is_integral_v<T>)
[[nodiscard, gnu::always_inline]] inline constexpr T
lcm(T a, T b) noexcept
{
  if ( a == T(0) || b == T(0) ) return T(0);
  const T g = math::gcd<T>(a, b);
  T av = (a < T(0)) ? T(-a) : a;
  T bv = (b < T(0)) ? T(-b) : b;
  return T((av / g) * bv);
}

// The product is formed only after division by the common factor and
// the range check. Zero has a valid common multiple even at a zero limit.
template<typename T>
  requires(micron::is_integral_v<T> && micron::is_unsigned_v<T>)
[[nodiscard]] inline constexpr arith::checked_result<T>
bounded_lcm(T a, T b, T maximum) noexcept
{
  if ( !a || !b ) return { 0, false };
  const T reduced = a / math::gcd<T>(a, b);
  if ( reduced > maximum / b ) return { 0, true };
  return { T(reduced * b), false };
}

// Exact nonnegative power. Select the unchecked forms only where all
// products are representable. The general path checks before storing a
// new square and never requires a wider integer type.
[[nodiscard]] inline constexpr arith::checked_result<u64>
bounded_power(u64 base, u64 exponent, u64 maximum) noexcept
{
  if ( !exponent || base < 2 ) {
    const auto value = exponent ? base : u64(1);
    return value > maximum ? arith::checked_result<u64>{ 0, true } : arith::checked_result<u64>{ value, false };
  }
  if ( exponent >= 64 ) return { 0, true };
  u64 result = 1;
  if ( exponent <= 8 && base <= 255 )
    result = math::power_loop(base, exponent);
  else if ( exponent <= 32 && base <= 3 )
    result = math::power(base, exponent);
  else {
    while ( exponent ) {
      if ( exponent & 1 ) {
        const auto product = arith::checked::mul(result, base);
        if ( product.overflow || product.value > maximum ) return { 0, true };
        result = product.value;
      }
      exponent >>= 1;
      if ( !exponent ) break;
      const auto square = arith::checked::mul(base, base);
      if ( square.overflow || square.value > maximum ) return { 0, true };
      base = square.value;
    }
  }
  if ( result > maximum ) return { 0, true };
  return { result, false };
}

template<typename T>
  requires(micron::is_integral_v<T>)
struct divmod_result {
  T quot;
  T rem;
};

template<typename T>
  requires(micron::is_integral_v<T>)
[[nodiscard, gnu::always_inline]] inline constexpr divmod_result<T>
divmod(T a, T b) noexcept
{
  T q = a / b;
  T r = a - q * b;
  if constexpr ( micron::is_signed_v<T> ) {
    if ( (r != T(0)) && ((r < T(0)) != (b < T(0))) ) {
      q = q - T(1);
      r = r + b;
    }
  }
  return { q, r };
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%
// factorials

template<typename T = u64>
  requires(micron::is_integral_v<T> || ieee754_floating<T>)
[[nodiscard, gnu::always_inline]] inline constexpr T
factorial(int n) noexcept
{
  T r{ 1 };
  for ( int i = 2; i <= n; ++i ) {
    r = r * T(i);
    if constexpr ( ieee754_floating<T> ) {
      if ( !ieee::is_finite(r) ) break;
    }
  }
  return r;
}

template<typename T = u64>
  requires(micron::is_integral_v<T>)
[[nodiscard, gnu::always_inline]] inline constexpr T
double_factorial(int n) noexcept
{
  T r{ 1 };
  for ( int i = n; i >= 2; i -= 2 ) r = r * T(i);
  return r;
}

template<typename T = u64>
  requires(micron::is_integral_v<T>)
[[nodiscard, gnu::flatten]] inline constexpr T
comb(int n, int k) noexcept
{
  if ( k < 0 || k > n ) return T(0);
  if ( k > n - k ) k = n - k;
  T r{ 1 };
  for ( int i = 0; i < k; ++i ) {
    T p{};
    if ( !__builtin_mul_overflow(r, T(n - i), &p) ) {
      r = T(p / T(i + 1));
      continue;
    }
    // C(n,i) * (n - i) can exceed T when C(n,i+1) does not; cancel the divisor before multiplying
    const T g = math::gcd<T>(r, T(i + 1));
    r = T(T(r / g) * T(T(n - i) / T(T(i + 1) / g)));
  }
  return r;
}

template<typename T = u64>
  requires(micron::is_integral_v<T>)
[[nodiscard, gnu::flatten]] inline constexpr T
perm(int n, int k) noexcept
{
  if ( k < 0 || k > n ) return T(0);
  T r{ 1 };
  for ( int i = 0; i < k; ++i ) r = r * T(n - i);
  return r;
}

// The bounded forms stop at the first unrepresentable result. Cancelling
// before multiplication keeps representable binomial coefficients exact.
[[nodiscard]] inline constexpr arith::checked_result<u64>
bounded_comb(u64 n, u64 k, u64 maximum) noexcept
{
  if ( k > n ) return { 0, false };
  if ( !maximum ) return { 0, true };
  if ( k > n - k ) k = n - k;
  u64 result = 1;
  for ( u64 i = 0; i < k; ++i ) {
    const auto product = arith::checked::mul(result, n - i);
    if ( !product.overflow )
      result = product.value / (i + 1);
    else {
      const u64 common = math::gcd<u64>(result, i + 1);
      const auto reduced = arith::checked::mul(result / common, (n - i) / ((i + 1) / common));
      if ( reduced.overflow ) return { 0, true };
      result = reduced.value;
    }
    if ( result > maximum ) return { 0, true };
  }
  return { result, false };
}

[[nodiscard]] inline constexpr arith::checked_result<u64>
bounded_perm(u64 n, u64 k, u64 maximum) noexcept
{
  if ( k > n ) return { 0, false };
  if ( !maximum ) return { 0, true };
  // Every partial product is bounded by 20! in this range.
  if ( n <= 20 ) {
    const auto value = perm<u64>(int(n), int(k));
    return { value <= maximum ? value : 0, value > maximum };
  }
  u64 result = 1;
  for ( u64 i = 0; i < k; ++i ) {
    const auto product = arith::checked::mul(result, n - i);
    if ( product.overflow || product.value > maximum ) return { 0, true };
    result = product.value;
  }
  return { result, false };
}

[[nodiscard]] inline constexpr arith::checked_result<u64>
bounded_double_factorial(u64 n, u64 maximum) noexcept
{
  // 33!! fits a u64, 34!! and 35!! already exceed it.
  if ( n > 33 ) return { 0, true };

  struct table {
    u64 values[34]{ 1, 1 };

    consteval table()
    {
      for ( u64 i = 2; i < 34; ++i ) values[i] = i * values[i - 2];
    }
  };

  static constexpr table exact{};
  const auto value = exact.values[n];
  return { value <= maximum ? value : 0, value > maximum };
}

#if defined(__micron_fast_math)
__micron_math_precise_begin
#endif
    // Prefer exact integer arithmetic while the count fits. Beyond that point
    // the monotone products reach binary64 overflow after a bounded prefix.
    [[nodiscard]] inline constexpr f64
    combinations(u64 n, u64 k) noexcept
{
  if ( k > n ) return 0;
  if ( k > n - k ) k = n - k;
  const auto exact = bounded_comb(n, k, ~u64(0));
  if ( !exact.overflow ) return f64(exact.value);
  f64 result = 1;
  for ( u64 i = 1; i <= k && ieee::is_finite(result); ++i ) result = (result / f64(i)) * f64(n - k + i);
  return result;
}

[[nodiscard]] inline constexpr f64
combinations_with_repetition(u64 n, u64 k) noexcept
{
  if ( !k ) return 1;
  if ( !n ) return 0;
  if ( n - 1 <= ~u64(0) - k ) return combinations(n - 1 + k, k);
  // A large count of choices and a small sample can still have a finite
  // result when their sum does not fit the index type.
  const u64 smaller = n - 1 < k ? n - 1 : k;
  const u64 larger = n - 1 < k ? k : n - 1;
  f64 result = 1;
  for ( u64 i = 1; i <= smaller && ieee::is_finite(result); ++i ) result = (result / f64(i)) * (f64(larger) + f64(i));
  return result;
}

[[nodiscard]] inline constexpr f64
permutations(u64 n, u64 k) noexcept
{
  if ( k > n ) return 0;
  const auto exact = bounded_perm(n, k, ~u64(0));
  if ( !exact.overflow ) return f64(exact.value);
  f64 result = 1;
  for ( u64 i = 0; i < k && ieee::is_finite(result); ++i ) result *= f64(n - i);
  return result;
}

[[nodiscard]] inline constexpr f64
permutations_with_repetition(u64 n, u64 k) noexcept
{
  if ( !k ) return 1;
  if ( n <= 1 ) return f64(n);
  if ( k >= 1024 ) return ieee::inf_v<f64>();
  f64 result = 1, factor = f64(n);
  while ( k > 1 ) {
    result *= (k & 1) ? factor : f64(1);
    factor *= factor;
    k >>= 1;
  }
  return result * factor;
}

[[nodiscard]] inline constexpr f64
double_factorial_real(u64 n) noexcept
{
  const auto exact = bounded_double_factorial(n, ~u64(0));
  if ( !exact.overflow ) return f64(exact.value);
  f64 result = 1;
  for ( ; n > 1 && ieee::is_finite(result); n -= 2 ) result *= f64(n);
  return result;
}

// The sum of group sizes must fit in u64. Multiplying successive choices
// cancels each factorial denominator before the next group is considered.
[[nodiscard]] inline constexpr f64
multinomial(const u64 *groups, usize count) noexcept
{
  if ( count && !groups ) return ieee::qnan_v<f64>();
  u64 total = 0;
  f64 result = 1;
  for ( usize i = 0; i < count; ++i ) {
    if ( groups[i] > ~u64(0) - total ) return ieee::qnan_v<f64>();
    total += groups[i];
    result *= combinations(total, groups[i]);
  }
  return result;
}

template<__impl::contiguous_sample C>
  requires micron::same_as<micron::remove_const_t<typename C::value_type>, u64>
[[nodiscard]] inline constexpr f64
multinomial(const C &groups) noexcept
{
  return multinomial(groups.cbegin(), groups.size());
}
#if defined(__micron_fast_math)
__micron_math_precise_end
#endif

    template<typename T>
  requires(micron::is_integral_v<T>)
[[gnu::flatten]] inline void
bincount(const T *__restrict__ x, usize n_x, u64 *__restrict__ counts, usize n_bins) noexcept
{
  for ( usize i = 0; i < n_bins; ++i ) counts[i] = 0;
  for ( usize i = 0; i < n_x; ++i ) {
    const T v = x[i];
    if ( v >= T(0) && static_cast<micron::make_unsigned_t<T>>(v) < n_bins ) ++counts[usize(v)];
  }
}

template<ieee754_floating F>
[[nodiscard, gnu::flatten]] inline constexpr usize
digitize(F x, const F *edges, usize n_edges) noexcept
{
  if ( n_edges == 0 ) return 0;
  if ( x < edges[0] ) return 0;
  if ( x >= edges[n_edges - 1] ) return n_edges;
  usize lo = 0, hi = n_edges - 1;
  while ( hi - lo > 1 ) {
    const usize mid = lo + (hi - lo) / 2;
    if ( edges[mid] <= x )
      lo = mid;
    else
      hi = mid;
  }
  return lo + 1;
}

// The ratio fits even for bin widths whose reciprocal would overflow.
__micron_math_precise_begin template<ieee754_floating F>
[[gnu::flatten]] inline void
histogram(const F *__restrict__ x, usize n_x, F lo, F hi, u64 *__restrict__ out_counts, usize n_bins) noexcept
{
  [[maybe_unused]] const __impl::gradual_underflow fp{};
  for ( usize i = 0; i < n_bins; ++i ) out_counts[i] = 0;
  if ( n_bins == 0 || hi <= lo || !ieee::is_finite(lo) || !ieee::is_finite(hi) ) return;
  const F scale = ieee::is_finite(hi - lo) ? F(1) : F(.5);
  const F start = scale * lo, width = scale * hi - start;
  for ( usize i = 0; i < n_x; ++i ) {
    const F v = x[i];
    if ( !ieee::is_finite(v) || !(v >= lo && v < hi) ) continue;
    const F position = ((scale * v - start) / width) * F(n_bins);
    const usize b = position < F(n_bins) ? usize(position) : n_bins - 1;
    ++out_counts[b];
  }
}

__micron_math_precise_end

    namespace __impl
{
  template<typename C>
  concept count_buffer = requires(C &counts) {
    { counts.begin() } -> micron::same_as<u64 *>;
    counts.size();
  };
}      // namespace __impl

template<__impl::contiguous_sample X, __impl::count_buffer Counts>
  requires micron::is_integral_v<typename X::value_type>
inline void
bincount(const X &values, Counts &counts) noexcept
{
  bincount(values.cbegin(), values.size(), counts.begin(), counts.size());
}

template<__impl::real_sample X, __impl::count_buffer Counts>
inline void
histogram(const X &values, typename X::value_type lo, typename X::value_type hi, Counts &counts) noexcept
{
  histogram(values.cbegin(), values.size(), lo, hi, counts.begin(), counts.size());
}

};      // namespace math
};      // namespace micron
