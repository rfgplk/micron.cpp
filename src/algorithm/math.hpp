
//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"
#include "../math/constants.hpp"
#include "../math/generic.hpp"
#include "../math/log.hpp"
#if defined(__micron_math_packed) && !defined(__micron_simd_generic)
#include "../math/simd/log.hpp"
#include "../math/simd/sqrt.hpp"
#endif
#include "../math/sqrt.hpp"
#include "../math/trig.hpp"
#include "../memory/actions.hpp"
#include "../memory/memory.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

#include "../bits/__visit_kv.hpp"
#include "../vector/vector.hpp"

namespace micron
{

// container agnostic functions for arith. operations on contiguous data
// T* sig. func. are blind iterators
// T& sig. func. take in a container which requires .begin and .end funcs
template<is_iterable_container T>
constexpr T &
sin(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = math::sin(static_cast<double>(*it));
  return cont;
}

template<is_iterable_container T>
constexpr T &
cos(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = math::cos(static_cast<double>(*it));
  return cont;
}

template<is_iterable_container T>
constexpr T &
tan(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = math::tan(static_cast<double>(*it));
  return cont;
}

template<is_iterable_container T>
constexpr T &
asin(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = math::asin(static_cast<double>(*it));
  return cont;
}

template<is_iterable_container T>
constexpr T &
acos(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = math::acos(static_cast<double>(*it));
  return cont;
}

template<is_iterable_container T>
constexpr T &
atan(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = math::atan(static_cast<double>(*it));
  return cont;
}

template<is_iterable_container T>
constexpr T &
sinh(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = math::sinh(static_cast<double>(*it));
  return cont;
}

template<is_iterable_container T>
constexpr T &
cosh(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = math::cosh(static_cast<double>(*it));
  return cont;
}

template<is_iterable_container T>
constexpr T &
tanh(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = math::tanh(static_cast<double>(*it));
  return cont;
}

template<is_iterable_container T>
constexpr T &
exp(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = math::exp(static_cast<double>(*it));
  return cont;
}

namespace __impl
{
enum class __math_op { log, log10, sqrt, cbrt };

template<__math_op Op, is_iterable_container T>
constexpr T &
__math_inplace(T &cont) noexcept
{
  auto *it = cont.begin();
  using F = remove_cvref_t<decltype(*it)>;
  const auto *end = cont.end();
  if ( it == end ) return cont;
#if defined(__micron_math_packed) && !defined(__micron_simd_generic)
  if !consteval {
    auto packets = [&]<typename V>() {
      constexpr usize lanes = sizeof(V) / sizeof(F);
      while ( usize(end - it) >= lanes ) {
        V x;
        __builtin_memcpy(&x, it, sizeof(V));
        if constexpr ( Op == __math_op::log ) x = math::mk::log(x);
        if constexpr ( Op == __math_op::log10 ) x = math::mk::log10(x);
        if constexpr ( Op == __math_op::sqrt ) x = math::mk::sqrt(x);
        if constexpr ( Op == __math_op::cbrt ) x = math::mk::cbrt(x);
        __builtin_memcpy(it, &x, sizeof(V));
        it += lanes;
      }
    };
    if constexpr ( is_floating_point_v<F> ) {
#if defined(__micron_x86_avx2)
      if constexpr ( sizeof(F) == 4 ) packets.template operator()<simd::f256>();
      if constexpr ( sizeof(F) == 8 ) packets.template operator()<simd::d256>();
#else
      if constexpr ( sizeof(F) == 4 ) packets.template operator()<simd::f128>();
#if !defined(__micron_arch_arm32)
      if constexpr ( sizeof(F) == 8 ) packets.template operator()<simd::d128>();
#endif
#endif
    }
  }
#endif
  using R = conditional_t<is_floating_point_v<F> && sizeof(F) == 4, f32, f64>;
  for ( ; it != end; ++it ) {
    if constexpr ( Op == __math_op::log ) *it = math::mkbits::log_ns::log(R(*it));
    if constexpr ( Op == __math_op::log10 ) *it = math::mkbits::log_ns::log10(R(*it));
    if constexpr ( Op == __math_op::sqrt ) *it = math::mkbits::sqrt_ns::sqrt(R(*it));
    if constexpr ( Op == __math_op::cbrt ) *it = math::mkbits::sqrt_ns::cbrt(R(*it));
  }
  return cont;
}
}

template<is_iterable_container T>
constexpr T &
log(T &cont) noexcept
{
  return __impl::__math_inplace<__impl::__math_op::log>(cont);
}

template<is_iterable_container T>
constexpr T &
log10(T &cont) noexcept
{
  return __impl::__math_inplace<__impl::__math_op::log10>(cont);
}

template<is_iterable_container T>
constexpr T &
sqrt(T &cont) noexcept
{
  return __impl::__math_inplace<__impl::__math_op::sqrt>(cont);
}

template<is_iterable_container T>
constexpr T &
cbrt(T &cont) noexcept
{
  return __impl::__math_inplace<__impl::__math_op::cbrt>(cont);
}

template<is_iterable_container T>
constexpr T &
absolute(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) {
    if constexpr ( micron::is_integral_v<typename T::value_type> && micron::is_signed_v<typename T::value_type> )
      *it = math::abs(*it);
    else if ( *it < typename T::value_type{} )
      *it = -*it;
  }
  return cont;
}

template<is_iterable_container T>
constexpr T &
sign(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = (*it > 0) - (*it < 0);
  return cont;
}

template<is_iterable_container T>
constexpr T &
clip(T &cont, const typename T::value_type lo, const typename T::value_type hi) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = (*it < lo) ? lo : ((*it > hi) ? hi : *it);
  return cont;
}

template<is_iterable_container T>
constexpr T &
degrees(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = *it * (180.0 / math::pi);
  return cont;
}

template<is_iterable_container T>
constexpr T &
radians(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = *it * (math::pi / 180.0);
  return cont;
}

template<is_iterable_container T>
constexpr T &
asinh(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = math::mkbits::hyp_ns::asinh(static_cast<f64>(*it));
  return cont;
}

template<is_iterable_container T>
constexpr T &
acosh(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = math::mkbits::hyp_ns::acosh(static_cast<f64>(*it));
  return cont;
}

template<is_iterable_container T>
constexpr T &
atanh(T &cont) noexcept
{
  for ( auto *it = cont.begin(); it != cont.end(); ++it ) *it = math::mkbits::hyp_ns::atanh(static_cast<f64>(*it));
  return cont;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
sin(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::sin(static_cast<double>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
cos(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::cos(static_cast<double>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
tan(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::tan(static_cast<double>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
asin(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::asin(static_cast<double>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
acos(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::acos(static_cast<double>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
atan(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::atan(static_cast<double>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
sinh(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::sinh(static_cast<double>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
cosh(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::cosh(static_cast<double>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
tanh(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::tanh(static_cast<double>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
exp(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::exp(static_cast<double>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
log(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::log(static_cast<double>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
log10(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::log10(static_cast<double>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
sqrt(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::sqrt(static_cast<double>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
cbrt(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::mkbits::sqrt_ns::cbrt(static_cast<f64>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
absolute(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) {
    if constexpr ( micron::is_integral_v<typename M::mapped_type> && micron::is_signed_v<typename M::mapped_type> )
      v = math::abs(v);
    else if ( v < typename M::mapped_type{} )
      v = -v;
  });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
sign(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = (v > 0) - (v < 0); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
clip(M &m, const typename M::mapped_type lo, const typename M::mapped_type hi) noexcept
{
  __impl::visit_kv(m, [&](const auto &, auto &v) { v = (v < lo) ? lo : ((v > hi) ? hi : v); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
degrees(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = v * (180.0 / math::pi); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
radians(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = v * (math::pi / 180.0); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
asinh(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::mkbits::hyp_ns::asinh(static_cast<f64>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
acosh(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::mkbits::hyp_ns::acosh(static_cast<f64>(v)); });
  return m;
}

template<is_mutable_map M>
  requires micron::is_arithmetic_v<typename M::mapped_type>
constexpr M &
atanh(M &m) noexcept
{
  __impl::visit_kv(m, [](const auto &, auto &v) { v = math::mkbits::hyp_ns::atanh(static_cast<f64>(v)); });
  return m;
}

// EXPERIMENTAL - DERIVATIVES, MIGHT REMOVE
// TODO: EXPAND OR REMOVE

template<typename F, typename T>
constexpr T
derivative(F f, T x, T h = T(1e-6)) noexcept
{
  return (f(x + h) - f(x - h)) / (T(2) * h);
}

namespace __impl
{
// A callable accepting a mutable vector can change every coordinate.
template<typename F, typename V>
auto
__evaluate_offset(F &f, const V &x, V &at)
{
  if constexpr ( micron::is_invocable_v<F &, const V &> ) {
    return f(static_cast<const V &>(at));
  } else {
    auto result = f(at);
    at = x;
    return result;
  }
}
}      // namespace __impl

// gradient of function f: R^n -> R
template<typename F, typename V>
V
jacobian(F f, const V &x, typename V::value_type h = typename V::value_type(1e-6)) noexcept
{
  using T = typename V::value_type;
  V grad = x;
  V at = x;
  for ( usize i = 0; i < x.size(); ++i ) {
    at[i] = x[i] + h;
    const auto plus = __impl::__evaluate_offset(f, x, at);
    at[i] = x[i] - h;
    const auto minus = __impl::__evaluate_offset(f, x, at);
    at[i] = x[i];
    grad[i] = (plus - minus) / (T(2) * h);
  }
  return grad;
}

// hessian of function f: R^n -> R
template<typename F, typename V>
auto
hessian(F f, const V &x, typename V::value_type h = typename V::value_type(1e-5)) noexcept
{
  using T = typename V::value_type;
  const usize n = x.size();
  auto H = [&] {
    if constexpr ( requires { typename V::template rebind<V>::type; } ) {
      using Matrix = typename V::template rebind<V>::type;
      return Matrix(n, V(n));
    } else {
      return micron::vector<V>(n, x);
    }
  }();
  if ( !n ) return H;
  V at = x;
  const auto center = __impl::__evaluate_offset(f, x, at);
  const T denom = T(4) * h * h;
  for ( usize i = 0; i < n; ++i ) {
    // The diagonal of the four-point stencil samples x +/- 2h and x twice.
    at[i] = x[i] + T(2) * h;
    const auto plus = __impl::__evaluate_offset(f, x, at);
    at[i] = x[i] - T(2) * h;
    const auto minus = __impl::__evaluate_offset(f, x, at);
    H[i][i] = ((plus - center) + (minus - center)) / denom;
    at[i] = x[i];
    for ( usize j = i + 1; j < n; ++j ) {
      auto eval = [&](T di, T dj) {
        at[i] = x[i] + di;
        at[j] = x[j] + dj;
        return __impl::__evaluate_offset(f, x, at);
      };
      const auto pp = eval(h, h);
      const auto pm = eval(h, -h);
      const auto mp = eval(-h, h);
      const auto mm = eval(-h, -h);
      H[i][j] = H[j][i] = ((pp - pm) - (mp - mm)) / denom;
      at[i] = x[i];
      at[j] = x[j];
    }
  }
  return H;
}
}      // namespace micron
