//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../compute/device.hpp"

namespace micron::math::activation::gpu
{
using compute::gpu::__value_t;
using compute::gpu::buffer;
using compute::gpu::plan;
using compute::gpu::real;

namespace __impl
{
inline constexpr char source[] = R"(
#if MC_BITS == 32
#define MC_COEFF(c) c##f
#else
#define MC_COEFF(c) c
#endif
inline T mc_logistic(T x) {
  T e = exp(-fabs(x));
  return (x < 0 ? e : (T)1) / (1 + e);
}
inline T mc_softplus(T x) { return fmax(x, (T)0) + log1p(exp(-fabs(x))); }
inline T mc_gelu(T x) {
  if (x >= (MC_BITS == 32 ? 6 : 9)) return x;
  if (x < -40) return -(T)0;
  return MC_COEFF(0.5) * x * erfc(-x * MC_COEFF(0.70710678118654752440));
}
inline T mc_approx(T x) {
  if (x > 64) return x;
  if (x < -64) return -(T)0;
  return x * mc_logistic(MC_COEFF(1.5957691216057308) * (x + MC_COEFF(0.044715) * x * x * x));
}
#undef MC_COEFF
#define MC_ACTIVATE(name, expr) \
kernel void name(global const T *src, global T *out, uint n, T a, T b) { \
  uint i = get_global_id(0); \
  if (i < n) { T x = src[i]; out[i] = (expr); } \
}
MC_ACTIVATE(mc_relu, x > 0 ? x : (T)0)
MC_ACTIVATE(mc_leaky_relu, x > 0 ? x : a*x)
MC_ACTIVATE(mc_elu, x > 0 ? x : a*expm1(x))
MC_ACTIVATE(mc_gelu_exact, mc_gelu(x))
MC_ACTIVATE(mc_gelu_approx, mc_approx(x))
MC_ACTIVATE(mc_silu, x*mc_logistic(x))
MC_ACTIVATE(mc_swish, x*mc_logistic(a*x))
MC_ACTIVATE(mc_mish, x*tanh(mc_softplus(x)))
MC_ACTIVATE(mc_hard_tanh, x < a ? a : x > b ? b : x)
MC_ACTIVATE(mc_softsign, x / (1 + fabs(x)))
MC_ACTIVATE(mc_hardswish, x <= -3 ? (T)0 : x >= 3 ? x : x*(x+3)*((T)1/6))
MC_ACTIVATE(mc_threshold, x > a ? x : b)
MC_ACTIVATE(mc_sigmoid, mc_logistic(x))
MC_ACTIVATE(mc_plus, mc_softplus(x))

kernel void mc_bias_gelu(global const T *src, global const T *bias, global T *out, uint n, uint cols) {
  uint i = get_global_id(0);
  if (i < n) out[i] = mc_gelu(src[i] + bias[i % cols]);
}
)";

template<real T, usize W>
[[nodiscard]] i32
apply(plan<T, W> &p, const char *entry, const buffer<T> &x, buffer<T> &y, usize n, T a = {}, T b = {}) noexcept
{
  if ( i32 e = p.read(n, x) ) return e;
  if ( i32 e = p.write(n, y) ) return e;
  if ( !n ) return 0;
  return p.template launch<source>(entry, n, x.storage(), y.storage(), u32(n), a, b);
}
}      // namespace __impl

#define MICRON_GPU_ACTIVATION(name, entry, params, args)                                                                                   \
  template<real T, usize W> [[nodiscard]] i32 name(plan<T, W> &p, const buffer<T> &x, buffer<T> &y, usize n params) noexcept               \
  {                                                                                                                                        \
    return __impl::apply(p, entry, x, y, n args);                                                                                          \
  }                                                                                                                                        \
  template<real T, usize W> [[nodiscard]] i32 name(plan<T, W> &p, buffer<T> &x, usize n params) noexcept { return name(p, x, x, n args); }

#define MICRON_GPU_ARGS(...) , __VA_ARGS__
MICRON_GPU_ACTIVATION(relu, "mc_relu", , )
MICRON_GPU_ACTIVATION(leaky_relu, "mc_leaky_relu", MICRON_GPU_ARGS(__value_t<T> alpha = T(0.01)), MICRON_GPU_ARGS(alpha))
MICRON_GPU_ACTIVATION(elu, "mc_elu", MICRON_GPU_ARGS(__value_t<T> alpha = T(1)), MICRON_GPU_ARGS(alpha))
MICRON_GPU_ACTIVATION(gelu, "mc_gelu_exact", , )
MICRON_GPU_ACTIVATION(gelu_approx, "mc_gelu_approx", , )
MICRON_GPU_ACTIVATION(silu, "mc_silu", , )
MICRON_GPU_ACTIVATION(swish, "mc_swish", MICRON_GPU_ARGS(__value_t<T> beta = T(1)), MICRON_GPU_ARGS(beta))
MICRON_GPU_ACTIVATION(mish, "mc_mish", , )
MICRON_GPU_ACTIVATION(hard_tanh, "mc_hard_tanh", MICRON_GPU_ARGS(__value_t<T> lo = T(-1), __value_t<T> hi = T(1)), MICRON_GPU_ARGS(lo, hi))
MICRON_GPU_ACTIVATION(softsign, "mc_softsign", , )
MICRON_GPU_ACTIVATION(hardswish, "mc_hardswish", , )
MICRON_GPU_ACTIVATION(threshold, "mc_threshold", MICRON_GPU_ARGS(__value_t<T> t, __value_t<T> v), MICRON_GPU_ARGS(t, v))
MICRON_GPU_ACTIVATION(sigmoid, "mc_sigmoid", , )
MICRON_GPU_ACTIVATION(softplus, "mc_plus", , )
#undef MICRON_GPU_ARGS
#undef MICRON_GPU_ACTIVATION

template<real T, usize W>
[[nodiscard]] i32
bias_gelu(plan<T, W> &p, const buffer<T> &x, const buffer<T> &bias, buffer<T> &out, usize rows, usize cols) noexcept
{
  if ( cols > compute::gpu::max_count || rows > compute::gpu::max_count / (cols ? cols : 1) ) return cl::invalid_value;
  const usize n = rows * cols;
  if ( i32 e = p.read(n, x) ) return e;
  if ( i32 e = p.write(n, out) ) return e;
  if ( !n ) return 0;
  if ( i32 e = p.read(cols, bias) ) return e;
  if ( &bias == &out ) return cl::copy_overlap;
  return p.template launch<__impl::source>("mc_bias_gelu", n, x.storage(), bias.storage(), out.storage(), u32(n), u32(cols));
}
}      // namespace micron::math::activation::gpu
