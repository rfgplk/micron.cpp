//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../__special/initializer_list"

#include "../../__vec_simd.hpp"
#include "../../bits/impl.hpp"
#include "../../constants.hpp"
#include "../../generic.hpp"
#include "../../log.hpp"
#include "../../mk.hpp"
#include "../../policy.hpp"
#include "../../sqrt.hpp"
#include "../../trig.hpp"

#include "../../../type_traits.hpp"
#include "../../../types.hpp"

#include "../../../except.hpp"

namespace micron
{

template<typename T = float>
  requires micron::is_floating_point_v<T>
struct alignas(micron::math::vec_align_v<T, 3>) vector_3 {
  T x, y, z;

  ~vector_3() = default;

  constexpr vector_3() : x(T{}), y(T{}), z(T{}) { }

  constexpr vector_3(T a, T b, T c) : x(a), y(b), z(c) { }

  constexpr vector_3(const vector_3<T> &o) = default;
  constexpr vector_3(vector_3<T> &&o) = default;

  constexpr vector_3(const std::initializer_list<T> &o)
  {
    if ( o.size() != 3 ) exc<except::library_error>("vector_3(): initializer_list size isn't equal to 3");
    auto it = o.begin();
    x = *it++;
    y = *it++;
    z = *it++;
  }

  constexpr vector_3<T> &operator=(const vector_3<T> &o) = default;
  constexpr vector_3<T> &operator=(vector_3<T> &&o) = default;

  constexpr vector_3<T>
  operator+(const vector_3<T> &o) const
  {
    return { x + o.x, y + o.y, z + o.z };
  }

  constexpr vector_3<T>
  operator-(const vector_3<T> &o) const
  {
    return { x - o.x, y - o.y, z - o.z };
  }

  constexpr vector_3<T> &
  operator+=(const vector_3<T> &o)
  {
    x += o.x;
    y += o.y;
    z += o.z;
    return *this;
  }

  constexpr vector_3<T> &
  operator-=(const vector_3<T> &o)
  {
    x -= o.x;
    y -= o.y;
    z -= o.z;
    return *this;
  }

  constexpr vector_3<T> &
  operator*=(const vector_3<T> &o)
  {
    x *= o.x;
    y *= o.y;
    z *= o.z;
    return *this;
  }

  constexpr vector_3<T> &
  operator/=(const vector_3<T> &o)
  {
    x /= o.x;
    y /= o.y;
    z /= o.z;
    return *this;
  }

  constexpr vector_3<T>
  operator*(T s) const
  {
    return { x * s, y * s, z * s };
  }

  constexpr vector_3<T> &
  operator*=(T s)
  {
    x *= s;
    y *= s;
    z *= s;
    return *this;
  }

  friend constexpr vector_3<T>
  operator*(T s, const vector_3<T> &v)
  {
    return { v.x * s, v.y * s, v.z * s };
  }

  constexpr vector_3<T>
  operator/(T s) const
  {
    return { x / s, y / s, z / s };
  }

  constexpr vector_3<T> &
  operator/=(T s)
  {
    x /= s;
    y /= s;
    z /= s;
    return *this;
  }

  friend constexpr vector_3<T>
  operator/(T s, const vector_3<T> &v)
  {
    return { s / v.x, s / v.y, s / v.z };
  }

  constexpr vector_3<T>
  operator/(const vector_3<T> &v) const
  {
    return quotient(v);
  }

  constexpr vector_3<T>
  operator+(T s) const
  {
    return { x + s, y + s, z + s };
  }

  constexpr vector_3<T>
  operator-(T s) const
  {
    return { x - s, y - s, z - s };
  }

  friend constexpr vector_3<T>
  operator+(T s, const vector_3<T> &v)
  {
    return { s + v.x, s + v.y, s + v.z };
  }

  friend constexpr vector_3<T>
  operator-(T s, const vector_3<T> &v)
  {
    return { s - v.x, s - v.y, s - v.z };
  }

  constexpr vector_3<T>
  operator-() const
  {
    return { -x, -y, -z };
  }

  constexpr vector_3<T>
  product(const vector_3<T> &o) const
  {
    return { x * o.x, y * o.y, z * o.z };
  }

  constexpr vector_3<T>
  operator*(const vector_3<T> &o) const
  {
    return product(o);
  }

  constexpr vector_3<T>
  quotient(const vector_3<T> &o) const
  {
    return { x / o.x, y / o.y, z / o.z };
  }

  constexpr T
  dot(const vector_3<T> &o) const
  {
    return x * o.x + y * o.y + z * o.z;
  }

  constexpr vector_3<T>
  cross(const vector_3<T> &o) const
  {
    if !consteval {
#if defined(__micron_gfx_simd)
      if constexpr ( micron::is_same_v<T, f32> ) {
        vector_3<T> out{};
        const simd::f128 va = math::__vsimd::__load(reinterpret_cast<const float *>(&x));
        const simd::f128 vb = math::__vsimd::__load(reinterpret_cast<const float *>(&o.x));
        math::__vsimd::__store(reinterpret_cast<float *>(&out.x), math::__vsimd::__cross3(va, vb));
        return out;
      }
#endif
    }
    return { y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x };
  }

  constexpr T
  squared_norm() const
  {
    return x * x + y * y + z * z;
  }

  constexpr T
  magnitude() const
  {
    return math::fsqrt(squared_norm());
  }

  constexpr T
  l1_norm() const
  {
    return math::fabs(x) + math::fabs(y) + math::fabs(z);
  }

  constexpr T
  linf_norm() const
  {
    return math::fmax(math::fmax(math::fabs(x), math::fabs(y)), math::fabs(z));
  }

  constexpr T
  lp_norm(T p) const
  {
    return math::pow(math::pow(math::fabs(x), p) + math::pow(math::fabs(y), p) + math::pow(math::fabs(z), p), T{ 1 } / p);
  }

  constexpr T
  distance(const vector_3<T> &v) const
  {
    return (*this - v).magnitude();
  }

  constexpr T
  squared_distance(const vector_3<T> &v) const
  {
    return (*this - v).squared_norm();
  }

  constexpr vector_3<T>
  normalized() const
  {
    if !consteval {
#if defined(__micron_gfx_simd)
      if constexpr ( micron::is_same_v<T, f32> ) {
        // 16 B loads/stores are legal: sizeof == 16, lane 3 is our padding
        vector_3<T> out{};
        const simd::f128 vv = math::__vsimd::__load(reinterpret_cast<const float *>(&x));
        const simd::f128 n2 = math::__vsimd::__dot3_splat(vv, vv);
        const simd::f128 gmask = math::__vsimd::__cmp_le(n2, math::__vsimd::__splat(float(math::default_eps<T>())));
        const simd::f128 r = math::__vsimd::__mul(vv, math::__vsimd::__inv_sqrt_exact(n2));
        math::__vsimd::__store(reinterpret_cast<float *>(&out.x), math::__vsimd::__andnot(gmask, r));
        return out;
      }
#endif
    }
    T n2 = squared_norm();
    if ( n2 <= math::default_eps<T>() ) return { T{ 0 }, T{ 0 }, T{ 0 } };
    T inv = math::__vsimd::__inv_sqrt_exact_s(n2);
    return { x * inv, y * inv, z * inv };
  }

  constexpr vector_3<T>
  normalized(math::policy::fast_tag) const
  {
    if !consteval {
#if defined(__micron_gfx_simd)
      if constexpr ( micron::is_same_v<T, f32> ) {
        vector_3<T> out{};
        const simd::f128 vv = math::__vsimd::__load(reinterpret_cast<const float *>(&x));
        const simd::f128 n2 = math::__vsimd::__dot3_splat(vv, vv);
        const simd::f128 gmask = math::__vsimd::__cmp_le(n2, math::__vsimd::__splat(float(math::default_eps<T>())));
        const simd::f128 r = math::__vsimd::__mul(vv, math::__vsimd::__inv_sqrt_fast(n2));
        math::__vsimd::__store(reinterpret_cast<float *>(&out.x), math::__vsimd::__andnot(gmask, r));
        return out;
      }
#endif
    }
    T n2 = squared_norm();
    if ( n2 <= math::default_eps<T>() ) return { T{ 0 }, T{ 0 }, T{ 0 } };
    T inv;
    if constexpr ( micron::is_same_v<T, f32> )
      inv = math::__vsimd::__inv_sqrt_fast_s(n2);
    else
      inv = math::__vsimd::__inv_sqrt_exact_s(n2);
    return { x * inv, y * inv, z * inv };
  }

  constexpr vector_3<T> &
  normalize()
  {
    if !consteval {
#if defined(__micron_gfx_simd)
      if constexpr ( micron::is_same_v<T, f32> ) {
        const simd::f128 vv = math::__vsimd::__load(reinterpret_cast<const float *>(&x));
        const simd::f128 n2 = math::__vsimd::__dot3_splat(vv, vv);
        const simd::f128 gmask = math::__vsimd::__cmp_le(n2, math::__vsimd::__splat(float(math::default_eps<T>())));
        const simd::f128 r = math::__vsimd::__mul(vv, math::__vsimd::__inv_sqrt_exact(n2));
        math::__vsimd::__store(reinterpret_cast<float *>(&x), math::__vsimd::__select(gmask, vv, r));
        return *this;
      }
#endif
    }
    T n2 = squared_norm();
    if ( n2 <= math::default_eps<T>() ) return *this;
    T inv = math::__vsimd::__inv_sqrt_exact_s(n2);
    x *= inv;
    y *= inv;
    z *= inv;
    return *this;
  }

  constexpr vector_3<T> &
  normalize(math::policy::fast_tag)
  {
    if !consteval {
#if defined(__micron_gfx_simd)
      if constexpr ( micron::is_same_v<T, f32> ) {
        const simd::f128 vv = math::__vsimd::__load(reinterpret_cast<const float *>(&x));
        const simd::f128 n2 = math::__vsimd::__dot3_splat(vv, vv);
        const simd::f128 gmask = math::__vsimd::__cmp_le(n2, math::__vsimd::__splat(float(math::default_eps<T>())));
        const simd::f128 r = math::__vsimd::__mul(vv, math::__vsimd::__inv_sqrt_fast(n2));
        math::__vsimd::__store(reinterpret_cast<float *>(&x), math::__vsimd::__select(gmask, vv, r));
        return *this;
      }
#endif
    }
    T n2 = squared_norm();
    if ( n2 <= math::default_eps<T>() ) return *this;
    T inv;
    if constexpr ( micron::is_same_v<T, f32> )
      inv = math::__vsimd::__inv_sqrt_fast_s(n2);
    else
      inv = math::__vsimd::__inv_sqrt_exact_s(n2);
    x *= inv;
    y *= inv;
    z *= inv;
    return *this;
  }

  constexpr bool
  is_normalized(T eps = math::default_eps<T>()) const
  {
    T diff = squared_norm() - T{ 1 };
    return math::fabs(diff) <= eps;
  }

  constexpr T
  angle(const vector_3<T> &v) const
  {
    T denom = math::fsqrt(squared_norm()) * math::fsqrt(v.squared_norm());
    if ( denom <= math::fsqrt(math::default_eps<T>()) ) return T{ 0 };
    T c = dot(v) / denom;
    c = math::fclamp(c, T{ -1 }, T{ 1 });
    return math::acos(c);
  }

  constexpr T
  cos_angle(const vector_3<T> &v) const
  {
    T denom = math::fsqrt(squared_norm()) * math::fsqrt(v.squared_norm());
    if ( denom <= math::fsqrt(math::default_eps<T>()) ) return T{ 0 };
    return dot(v) / denom;
  }

  constexpr T
  scalar_project(const vector_3<T> &v) const
  {
    T n2 = v.squared_norm();
    if ( n2 <= math::default_eps<T>() ) return T{ 0 };
    return dot(v) / math::fsqrt(n2);
  }

  constexpr vector_3<T>
  project_onto(const vector_3<T> &v) const
  {
    T n2 = v.squared_norm();
    if ( n2 <= math::default_eps<T>() ) return { T{ 0 }, T{ 0 }, T{ 0 } };
    return v * (dot(v) / n2);
  }

  constexpr vector_3<T>
  reject_from(const vector_3<T> &v) const
  {
    return *this - project_onto(v);
  }

  constexpr vector_3<T>
  reflect(const vector_3<T> &normal) const
  {
    return *this - normal * (T{ 2 } * dot(normal));
  }

  constexpr vector_3<T>
  refract(const vector_3<T> &normal, T eta) const
  {
    T nd = dot(normal);
    T k = T{ 1 } - eta * eta * (T{ 1 } - nd * nd);
    if ( k < T{ 0 } ) return {};
    return *this * eta - normal * (eta * nd + math::fsqrt(k));
  }

  constexpr vector_3<T>
  abs() const
  {
    return { math::fabs(x), math::fabs(y), math::fabs(z) };
  }

  constexpr vector_3<T>
  sign() const
  {
    return { static_cast<T>(math::isign(x)), static_cast<T>(math::isign(y)), static_cast<T>(math::isign(z)) };
  }

  constexpr vector_3<T>
  floor() const
  {
    return { math::ffloor(x), math::ffloor(y), math::ffloor(z) };
  }

  constexpr vector_3<T>
  ceil() const
  {
    return { math::fceil(x), math::fceil(y), math::fceil(z) };
  }

  constexpr vector_3<T>
  round() const
  {
    return { math::fround(x), math::fround(y), math::fround(z) };
  }

  constexpr vector_3<T>
  trunc() const
  {
    return { math::ftrunc(x), math::ftrunc(y), math::ftrunc(z) };
  }

  constexpr vector_3<T>
  frac() const
  {
    return { math::ffract(x), math::ffract(y), math::ffract(z) };
  }

  constexpr vector_3<T>
  clamp(T lo, T hi) const
  {
    return { math::fclamp(x, lo, hi), math::fclamp(y, lo, hi), math::fclamp(z, lo, hi) };
  }

  constexpr vector_3<T>
  clamp(const vector_3<T> &lo, const vector_3<T> &hi) const
  {
    return { math::fclamp(x, lo.x, hi.x), math::fclamp(y, lo.y, hi.y), math::fclamp(z, lo.z, hi.z) };
  }

  constexpr vector_3<T>
  saturate() const
  {
    return { math::fclamp(x, T{ 0 }, T{ 1 }), math::fclamp(y, T{ 0 }, T{ 1 }), math::fclamp(z, T{ 0 }, T{ 1 }) };
  }

  constexpr vector_3<T>
  step(T edge) const
  {
    return { math::step(edge, x), math::step(edge, y), math::step(edge, z) };
  }

  constexpr vector_3<T>
  smoothstep(T e0, T e1) const
  {
    return { math::smoothstep(e0, e1, x), math::smoothstep(e0, e1, y), math::smoothstep(e0, e1, z) };
  }

  constexpr vector_3<T>
  sqrt() const
  {
    return { math::fsqrt(x), math::fsqrt(y), math::fsqrt(z) };
  }

  constexpr vector_3<T>
  rsqrt() const
  {
    return { math::frsqrt(x), math::frsqrt(y), math::frsqrt(z) };
  }

  constexpr vector_3<T>
  exp() const
  {
    return { math::exp(x), math::exp(y), math::exp(z) };
  }

  constexpr vector_3<T>
  exp2() const
  {
    return { math::exp2(x), math::exp2(y), math::exp2(z) };
  }

  constexpr vector_3<T>
  log() const
  {
    return { math::log(x), math::log(y), math::log(z) };
  }

  constexpr vector_3<T>
  log2() const
  {
    return { math::log2(x), math::log2(y), math::log2(z) };
  }

  constexpr vector_3<T>
  log10() const
  {
    return { math::log10(x), math::log10(y), math::log10(z) };
  }

  constexpr vector_3<T>
  sin() const
  {
    return { math::sin(x), math::sin(y), math::sin(z) };
  }

  constexpr vector_3<T>
  cos() const
  {
    return { math::cos(x), math::cos(y), math::cos(z) };
  }

  constexpr vector_3<T>
  tan() const
  {
    return { math::tan(x), math::tan(y), math::tan(z) };
  }

  constexpr vector_3<T>
  asin() const
  {
    return { math::asin(x), math::asin(y), math::asin(z) };
  }

  constexpr vector_3<T>
  acos() const
  {
    return { math::acos(x), math::acos(y), math::acos(z) };
  }

  constexpr vector_3<T>
  atan() const
  {
    return { math::atan(x), math::atan(y), math::atan(z) };
  }

  constexpr vector_3<T>
  sinh() const
  {
    return { math::sinh(x), math::sinh(y), math::sinh(z) };
  }

  constexpr vector_3<T>
  cosh() const
  {
    return { math::cosh(x), math::cosh(y), math::cosh(z) };
  }

  constexpr vector_3<T>
  tanh() const
  {
    return { math::tanh(x), math::tanh(y), math::tanh(z) };
  }

  constexpr vector_3<T>
  erf() const
  {
    return { math::erf(x), math::erf(y), math::erf(z) };
  }

  constexpr vector_3<T>
  erfc() const
  {
    return { math::erfc(x), math::erfc(y), math::erfc(z) };
  }

  constexpr vector_3<T>
  gamma() const
  {
    return { math::tgamma(x), math::tgamma(y), math::tgamma(z) };
  }

  constexpr vector_3<T>
  min(const vector_3<T> &v) const
  {
    return { math::fmin(x, v.x), math::fmin(y, v.y), math::fmin(z, v.z) };
  }

  constexpr vector_3<T>
  max(const vector_3<T> &v) const
  {
    return { math::fmax(x, v.x), math::fmax(y, v.y), math::fmax(z, v.z) };
  }

  constexpr vector_3<T>
  fmin(const vector_3<T> &v) const
  {
    return min(v);
  }

  constexpr vector_3<T>
  fmax(const vector_3<T> &v) const
  {
    return max(v);
  }

  constexpr vector_3<T>
  pow(const vector_3<T> &v) const
  {
    return { math::pow(x, v.x), math::pow(y, v.y), math::pow(z, v.z) };
  }

  constexpr vector_3<T>
  pow(T s) const
  {
    return { math::pow(x, s), math::pow(y, s), math::pow(z, s) };
  }

  friend constexpr vector_3<T>
  pow(T s, const vector_3<T> &v)
  {
    return { math::pow(s, v.x), math::pow(s, v.y), math::pow(s, v.z) };
  }

  constexpr vector_3<T>
  atan2(const vector_3<T> &v) const
  {
    return { math::atan2(x, v.x), math::atan2(y, v.y), math::atan2(z, v.z) };
  }

  constexpr vector_3<T>
  atan2(T s) const
  {
    return { math::atan2(x, s), math::atan2(y, s), math::atan2(z, s) };
  }

  constexpr T
  sum() const
  {
    return x + y + z;
  }

  constexpr T
  mean() const
  {
    return (x + y + z) / T{ 3 };
  }

  constexpr T
  prod() const
  {
    return x * y * z;
  }

  constexpr T
  min_component() const
  {
    return math::fmin(math::fmin(x, y), z);
  }

  constexpr T
  max_component() const
  {
    return math::fmax(math::fmax(x, y), z);
  }

  constexpr int
  argmin() const
  {
    if ( x <= y && x <= z ) return 0;
    if ( y <= z ) return 1;
    return 2;
  }

  constexpr int
  argmax() const
  {
    if ( x >= y && x >= z ) return 0;
    if ( y >= z ) return 1;
    return 2;
  }

  constexpr bool
  all() const
  {
    return x != T{} && y != T{} && z != T{};
  }

  constexpr bool
  any() const
  {
    return x != T{} || y != T{} || z != T{};
  }

  constexpr bool
  operator==(const vector_3<T> &o) const
  {
    return x == o.x && y == o.y && z == o.z;
  }

  constexpr bool
  operator!=(const vector_3<T> &o) const
  {
    return !(*this == o);
  }

  constexpr bool
  almost_equal(const vector_3<T> &o, T eps = math::default_eps<T>()) const
  {
    return math::fabs(x - o.x) <= eps && math::fabs(y - o.y) <= eps && math::fabs(z - o.z) <= eps;
  }

  constexpr vector_3<T>
  operator<(const vector_3<T> &o) const
  {
    return { static_cast<T>(x < o.x), static_cast<T>(y < o.y), static_cast<T>(z < o.z) };
  }

  constexpr vector_3<T>
  operator<=(const vector_3<T> &o) const
  {
    return { static_cast<T>(x <= o.x), static_cast<T>(y <= o.y), static_cast<T>(z <= o.z) };
  }

  constexpr vector_3<T>
  operator>(const vector_3<T> &o) const
  {
    return { static_cast<T>(x > o.x), static_cast<T>(y > o.y), static_cast<T>(z > o.z) };
  }

  constexpr vector_3<T>
  operator>=(const vector_3<T> &o) const
  {
    return { static_cast<T>(x >= o.x), static_cast<T>(y >= o.y), static_cast<T>(z >= o.z) };
  }

  constexpr vector_3<T>
  operator<(T s) const
  {
    return { static_cast<T>(x < s), static_cast<T>(y < s), static_cast<T>(z < s) };
  }

  constexpr vector_3<T>
  operator<=(T s) const
  {
    return { static_cast<T>(x <= s), static_cast<T>(y <= s), static_cast<T>(z <= s) };
  }

  constexpr vector_3<T>
  operator>(T s) const
  {
    return { static_cast<T>(x > s), static_cast<T>(y > s), static_cast<T>(z > s) };
  }

  constexpr vector_3<T>
  operator>=(T s) const
  {
    return { static_cast<T>(x >= s), static_cast<T>(y >= s), static_cast<T>(z >= s) };
  }

  friend constexpr vector_3<T>
  operator<(T s, const vector_3<T> &v)
  {
    return { static_cast<T>(s < v.x), static_cast<T>(s < v.y), static_cast<T>(s < v.z) };
  }

  friend constexpr vector_3<T>
  operator<=(T s, const vector_3<T> &v)
  {
    return { static_cast<T>(s <= v.x), static_cast<T>(s <= v.y), static_cast<T>(s <= v.z) };
  }

  friend constexpr vector_3<T>
  operator>(T s, const vector_3<T> &v)
  {
    return { static_cast<T>(s > v.x), static_cast<T>(s > v.y), static_cast<T>(s > v.z) };
  }

  friend constexpr vector_3<T>
  operator>=(T s, const vector_3<T> &v)
  {
    return { static_cast<T>(s >= v.x), static_cast<T>(s >= v.y), static_cast<T>(s >= v.z) };
  }

  constexpr T
  xx() const
  {
    return x;
  }

  constexpr T
  yy() const
  {
    return y;
  }

  constexpr T
  zz() const
  {
    return z;
  }

  constexpr vector_2<T>
  xy() const
  {
    return { x, y };
  }

  constexpr vector_2<T>
  xz() const
  {
    return { x, z };
  }

  constexpr vector_2<T>
  yx() const
  {
    return { y, x };
  }

  constexpr vector_2<T>
  yz() const
  {
    return { y, z };
  }

  constexpr vector_2<T>
  zx() const
  {
    return { z, x };
  }

  constexpr vector_2<T>
  zy() const
  {
    return { z, y };
  }

  constexpr vector_2<T>
  xx_() const
  {
    return { x, x };
  }

  constexpr vector_2<T>
  yy_() const
  {
    return { y, y };
  }

  constexpr vector_2<T>
  zz_() const
  {
    return { z, z };
  }

  constexpr vector_3<T>
  xyz() const
  {
    return { x, y, z };
  }

  constexpr vector_3<T>
  xzy() const
  {
    return { x, z, y };
  }

  constexpr vector_3<T>
  yxz() const
  {
    return { y, x, z };
  }

  constexpr vector_3<T>
  yzx() const
  {
    return { y, z, x };
  }

  constexpr vector_3<T>
  zxy() const
  {
    return { z, x, y };
  }

  constexpr vector_3<T>
  zyx() const
  {
    return { z, y, x };
  }

  constexpr vector_3<T>
  xxx() const
  {
    return { x, x, x };
  }

  constexpr vector_3<T>
  yyy() const
  {
    return { y, y, y };
  }

  constexpr vector_3<T>
  zzz() const
  {
    return { z, z, z };
  }

  constexpr T
  r() const
  {
    return x;
  }

  constexpr T
  g() const
  {
    return y;
  }

  constexpr T
  b() const
  {
    return z;
  }

  constexpr vector_2<T>
  rg() const
  {
    return { x, y };
  }

  constexpr vector_2<T>
  rb() const
  {
    return { x, z };
  }

  constexpr vector_2<T>
  gb() const
  {
    return { y, z };
  }

  constexpr vector_3<T>
  rgb() const
  {
    return { x, y, z };
  }

  constexpr vector_3<T>
  bgr() const
  {
    return { z, y, x };
  }

  constexpr T
  u() const
  {
    return x;
  }

  constexpr T
  v() const
  {
    return y;
  }

  constexpr T
  w() const
  {
    return z;
  }

  constexpr vector_2<T>
  uv() const
  {
    return { x, y };
  }

  constexpr vector_3<T>
  uvw() const
  {
    return { x, y, z };
  }

  constexpr vector_3<T>
  fma(const vector_3<T> &v, const vector_3<T> &w) const
  {
    return { math::ffma(x, v.x, w.x), math::ffma(y, v.y, w.y), math::ffma(z, v.z, w.z) };
  }

  constexpr vector_3<T>
  fma(T s, const vector_3<T> &w) const
  {
    return { math::ffma(x, s, w.x), math::ffma(y, s, w.y), math::ffma(z, s, w.z) };
  }

  constexpr vector_3<T>
  mul_add(const vector_3<T> &v, const vector_3<T> &w) const
  {
    return fma(v, w);
  }

  constexpr vector_3<T>
  mul_add(T s, const vector_3<T> &w) const
  {
    return fma(s, w);
  }

  constexpr vector_3<T>
  perp(const vector_3<T> &v) const
  {
    return cross(v);
  }

  constexpr vector_3<T>
  rotated(const vector_3<T> &axis, T theta) const
  {
    T c = math::cos(theta);
    T s_ = math::sin(theta);
    return *this * c + axis.cross(*this) * s_ + axis * (axis.dot(*this) * (T{ 1 } - c));
  }
};

}      // namespace micron
