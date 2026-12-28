//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "engine.hpp"

namespace micron::parallel::gpu
{
// NOTE: expressions are trusted opencl c supplied at compile time
template<fixed_string Expr, usize Inputs>
consteval auto
__map_kernel()
{
  constexpr auto args = [] {
    if constexpr ( Inputs == 0 ) return fixed_string("");
    if constexpr ( Inputs == 1 ) return fixed_string("global const T *left, ");
    if constexpr ( Inputs == 2 ) return fixed_string("global const T *left, global const T *right, ");
  }();
  constexpr auto load = [] {
    if constexpr ( Inputs == 0 ) return fixed_string("");
    if constexpr ( Inputs == 1 ) return fixed_string("  T x = left[i];\n");
    if constexpr ( Inputs == 2 ) return fixed_string("  T x = left[i], y = right[i];\n");
  }();
  return __kernel_text(fixed_string("kernel void mc_map("), args, fixed_string(R"(global T *out, uint n, T a, T b) {
  uint i = get_global_id(0);
  if (i >= n) return;
)"),
                       load, fixed_string("  out[i] = ("), Expr, fixed_string(");\n}\n"));
}

template<fixed_string Expr, usize Inputs> inline constexpr auto __transform_source = __map_kernel<Expr, Inputs>();

template<fixed_string Expr, element T, usize W>
[[nodiscard]] i32
generate(plan<T, W> &p, buffer<T> &out, usize n, __value_t<T> a = {}, __value_t<T> b = {}) noexcept
{
  if ( !n ) return 0;
  if ( i32 err = p.write(n, out) ) return err;
  return p.template launch<__transform_source<Expr, 0>>("mc_map", n, out.storage(), static_cast<u32>(n), a, b);
}

template<fixed_string Expr, element T, usize W>
[[nodiscard]] i32
transform(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, __value_t<T> a = {}, __value_t<T> b = {}) noexcept
{
  if ( !n ) return 0;
  if ( i32 err = p.read(n, in) ) return err;
  if ( i32 err = p.write(n, out) ) return err;
  return p.template launch<__transform_source<Expr, 1>>("mc_map", n, in.storage(), out.storage(), static_cast<u32>(n), a, b);
}

template<fixed_string Expr, element T, usize W>
[[nodiscard]] i32
transform(plan<T, W> &p, const buffer<T> &in, const buffer<T> &rhs, buffer<T> &out, usize n, __value_t<T> a = {},
          __value_t<T> b = {}) noexcept
{
  if ( !n ) return 0;
  if ( i32 err = p.read(n, in, rhs) ) return err;
  if ( i32 err = p.write(n, out) ) return err;
  return p.template launch<__transform_source<Expr, 2>>("mc_map", n, in.storage(), rhs.storage(), out.storage(), static_cast<u32>(n), a, b);
}

template<fixed_string Expr, element T, usize W>
[[nodiscard]] i32
for_each(plan<T, W> &p, buffer<T> &values, usize n, __value_t<T> a = {}, __value_t<T> b = {}) noexcept
{
  return transform<Expr>(p, values, values, n, a, b);
}

template<element T, usize W>
[[nodiscard]] i32
iota(plan<T, W> &p, buffer<T> &out, usize n, __value_t<T> first = {}) noexcept
{
  if constexpr ( is_same_v<T, i32> ) return generate<"as_int(as_uint(a) + i)">(p, out, n, first);
  if constexpr ( is_same_v<T, i64> ) return generate<"as_long(as_ulong(a) + i)">(p, out, n, first);
  return generate<"a + (T)i">(p, out, n, first);
}

inline constexpr char __arith_source[] = R"(
#define MC_UNARY(name,expr) \
kernel void mc_##name(global T *data, uint n) { \
  uint i = get_global_id(0); \
  if (i < n) { T x = data[i]; data[i] = expr; } \
}
#define MC_SCALAR(name,expr) \
kernel void mc_##name(global T *data, uint n, T a) { \
  uint i = get_global_id(0); \
  if (i < n) { T x = data[i]; data[i] = expr; } \
}
#if MC_FLOAT
typedef T U;
#define MC_CAST(x) (x)
#elif MC_BITS == 32
typedef uint U;
#if MC_SIGNED
#define MC_CAST(x) as_int(x)
#else
#define MC_CAST(x) (x)
#endif
#else
typedef ulong U;
#if MC_SIGNED
#define MC_CAST(x) as_long(x)
#else
#define MC_CAST(x) (x)
#endif
#endif
MC_SCALAR(add,MC_CAST((U)x + (U)a))
MC_SCALAR(subtract,MC_CAST((U)x - (U)a))
MC_SCALAR(multiply,MC_CAST((U)x * (U)a))
#if MC_SIGNED && !MC_FLOAT
MC_SCALAR(divide,(x == MC_MIN && a == -1) ? x : x / a)
#else
MC_SCALAR(divide,x / a)
#endif
MC_UNARY(sign,mc_test(x,0,4) - mc_test(x,0,2))
#if MC_FLOAT
MC_UNARY(absolute,fabs(x))
MC_SCALAR(pow,pow(x,a))
MC_UNARY(round,round(x))
MC_UNARY(ceil,ceil(x))
MC_UNARY(floor,floor(x))
MC_UNARY(sin,sin(x))
MC_UNARY(cos,cos(x))
MC_UNARY(tan,tan(x))
MC_UNARY(asin,asin(x))
MC_UNARY(acos,acos(x))
MC_UNARY(atan,atan(x))
MC_UNARY(sinh,sinh(x))
MC_UNARY(cosh,cosh(x))
MC_UNARY(tanh,tanh(x))
MC_UNARY(asinh,asinh(x))
MC_UNARY(acosh,acosh(x))
MC_UNARY(atanh,atanh(x))
MC_UNARY(exp,exp(x))
MC_UNARY(log,log(x))
MC_UNARY(log10,log10(x))
MC_UNARY(sqrt,sqrt(x))
MC_UNARY(cbrt,cbrt(x))
MC_UNARY(degrees,degrees(x))
MC_UNARY(radians,radians(x))
#else
MC_UNARY(absolute,MC_CAST(abs(x)))
inline T mc_power(U x, T n) {
  U result = 1;
  for (; n; n >>= 1) {
    if (n & 1) result *= x;
    if (n > 1) x *= x;
  }
  return MC_CAST(result);
}
MC_SCALAR(pow,mc_power(x,a))
#endif
)";

#define MICRON_GPU_SCALAR(NAME, INVALID)                                                                                                   \
  template<element T, usize W> [[nodiscard]] i32 NAME(plan<T, W> &p, buffer<T> &values, usize n, __value_t<T> a) noexcept                  \
  {                                                                                                                                        \
    if ( !n ) return 0;                                                                                                                    \
    if constexpr ( is_integral_v<T> )                                                                                                      \
      if ( INVALID ) return cl::invalid_value;                                                                                             \
    if ( i32 err = p.update(n, values) ) return err;                                                                                       \
    return p.template launch<__arith_source>("mc_" #NAME, n, values.storage(), static_cast<u32>(n), a);                                    \
  }
MICRON_GPU_SCALAR(add, false)
MICRON_GPU_SCALAR(subtract, false)
MICRON_GPU_SCALAR(multiply, false)
MICRON_GPU_SCALAR(divide, a == 0)
MICRON_GPU_SCALAR(pow, a < 0)
#undef MICRON_GPU_SCALAR

#define MICRON_GPU_UNARY(NAME, VALID)                                                                                                      \
  template<element T, usize W>                                                                                                             \
    requires(VALID)                                                                                                                        \
  [[nodiscard]] i32 NAME(plan<T, W> &p, buffer<T> &values, usize n) noexcept                                                               \
  {                                                                                                                                        \
    if ( !n ) return 0;                                                                                                                    \
    if ( i32 err = p.update(n, values) ) return err;                                                                                       \
    return p.template launch<__arith_source>("mc_" #NAME, n, values.storage(), static_cast<u32>(n));                                       \
  }
MICRON_GPU_UNARY(absolute, true)
MICRON_GPU_UNARY(sign, true)
MICRON_GPU_UNARY(round, is_floating_point_v<T>)
MICRON_GPU_UNARY(ceil, is_floating_point_v<T>)
MICRON_GPU_UNARY(floor, is_floating_point_v<T>)
MICRON_GPU_UNARY(sin, is_floating_point_v<T>)
MICRON_GPU_UNARY(cos, is_floating_point_v<T>)
MICRON_GPU_UNARY(tan, is_floating_point_v<T>)
MICRON_GPU_UNARY(asin, is_floating_point_v<T>)
MICRON_GPU_UNARY(acos, is_floating_point_v<T>)
MICRON_GPU_UNARY(atan, is_floating_point_v<T>)
MICRON_GPU_UNARY(sinh, is_floating_point_v<T>)
MICRON_GPU_UNARY(cosh, is_floating_point_v<T>)
MICRON_GPU_UNARY(tanh, is_floating_point_v<T>)
MICRON_GPU_UNARY(asinh, is_floating_point_v<T>)
MICRON_GPU_UNARY(acosh, is_floating_point_v<T>)
MICRON_GPU_UNARY(atanh, is_floating_point_v<T>)
MICRON_GPU_UNARY(exp, is_floating_point_v<T>)
MICRON_GPU_UNARY(log, is_floating_point_v<T>)
MICRON_GPU_UNARY(log10, is_floating_point_v<T>)
MICRON_GPU_UNARY(sqrt, is_floating_point_v<T>)
MICRON_GPU_UNARY(cbrt, is_floating_point_v<T>)
MICRON_GPU_UNARY(degrees, is_floating_point_v<T>)
MICRON_GPU_UNARY(radians, is_floating_point_v<T>)
#undef MICRON_GPU_UNARY

template<element T, usize W>
[[nodiscard]] i32
clip(plan<T, W> &p, buffer<T> &values, usize n, __value_t<T> lo, __value_t<T> hi) noexcept
{
  if ( hi < lo ) return cl::invalid_value;
  return for_each<"mc_test(x,a,2) ? a : mc_test(x,b,4) ? b : x">(p, values, n, lo, hi);
}
}      // namespace micron::parallel::gpu
