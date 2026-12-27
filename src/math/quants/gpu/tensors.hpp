//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../parallel/gpu/numeric.hpp"
#include "../../activation/gpu/activation.hpp"
#include "../../constants.hpp"

namespace micron::math::quants::gpu
{
using activation::gpu::leaky_relu;
using activation::gpu::relu;
using activation::gpu::sigmoid;
using compute::gpu::__value_t;
using compute::gpu::batch_view;
using compute::gpu::buffer;
using compute::gpu::max_count;
using compute::gpu::plan;
using compute::gpu::real;
using parallel::gpu::max;
using parallel::gpu::min;
using parallel::gpu::sum;

namespace __tensor
{
inline constexpr char source[] = R"(
inline uint mc_index(uint i, uint4 shape) {
  uint r = i / shape.y;
  return (r / shape.x)*shape.w + (r % shape.x)*shape.z + i % shape.y;
}
kernel void mc_dense(global const T *x, global const T *y, global T *z, uint n, uint op) {
  uint i=get_global_id(0);
  if(i>=n) return;
  T u=x[i], v=y[i];
  z[i]=op==0 ? u+v : op==1 ? u-v : op==2 ? u*v : u/v;
}

kernel void mc_arithmetic(global const T *x, global const T *y, global T *z, uint4 a, uint4 b, uint4 c, uint n, uint op) {
  uint i = get_global_id(0);
  if (i >= n) return;
  T u = x[mc_index(i,a)], v = y[mc_index(i,b)];
  z[mc_index(i,c)] = op == 0 ? u+v : op == 1 ? u-v : op == 2 ? u*v : u/v;
}

inline T mc_reduce(local T *s, T x, uint t, int largest) {
  s[t] = x;
  for (uint d=W/2; d; d>>=1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (t < d) s[t] = largest ? fmax(s[t],s[t+d]) : s[t]+s[t+d];
  }
  barrier(CLK_LOCAL_MEM_FENCE);
  T result=s[0];
  barrier(CLK_LOCAL_MEM_FENCE);
  return result;
}

// NOTE: combine long ranges by rescaling each partial sum to the global maximum
kernel void mc_partition_sum(global const T *x, global T *stats, uint n, uint final) {
  uint g=get_group_id(0), t=get_local_id(0), i=get_global_id(0), stride=get_global_size(0);
  local T s[W];
  T peak=MC_MIN;
  for (uint j=i; j<n; j+=stride) peak=fmax(peak,final ? x[2*j] : x[j]);
  peak=mc_reduce(s,peak,t,1);
  T sum=0;
  if (peak!=MC_MIN) {
    for (uint j=i; j<n; j+=stride) {
      T weight=final ? x[2*j+1] : (T)1;
      T v=final ? x[2*j] : x[j];
      sum+=weight*exp(v-peak);
    }
  }
  sum=mc_reduce(s,sum,t,0);
  if (!t) {
    stats[2*g]=peak;
    stats[2*g+1]=final ? (T)1/sum : sum;
  }
}
kernel void mc_probability(global const T *x, global T *y, global const T *stats, uint n) {
  uint i=get_global_id(0);
  if (i<n) y[i]=exp(x[i]-stats[0])*stats[1];
}

// NOTE: keep short rows in registers and avoid workgroup barriers
kernel void mc_short(global const T *x, global T *z, uint4 a, uint4 b, uint rows, uint mode, T eps) {
  uint r=get_global_id(0), n=a.y;
  if (r>=rows) return;
  uint i=(r/a.x)*a.w+(r%a.x)*a.z, o=(r/a.x)*b.w+(r%a.x)*b.z;
  int largest=mode==1 || mode==3 || mode==4;
  T u=largest ? MC_MIN : (T)0, v=0, magnitude=0;
  T values[16];
  #pragma unroll
  for (uint j=0;j<16;++j) if(j<n) {
    values[j]=x[i+j];
    if (mode==5) magnitude=fmax(magnitude,fabs(values[j]));
    else u=largest ? fmax(u,values[j]) : u+values[j];
  }
  if(mode<3) { z[r]=mode==2 ? u/n : u; return; }
  if(mode==5) {
    magnitude=fmax(magnitude,sqrt(eps));
    if (magnitude==0) magnitude=1;
    T origin=values[0]/magnitude;
    #pragma unroll
    for (uint j=0;j<16;++j) if(j<n) { values[j]=values[j]/magnitude-origin; u+=values[j]; }
    u/=n;
    eps=(eps/magnitude)/magnitude;
  }
  #pragma unroll
  for (uint j=0;j<16;++j) if(j<n) {
    T d=values[j]-u;
    T term=largest ? exp(d) : d*d;
    values[j]=mode==3 ? term : d;
    v+=term;
  }
  T scale=mode==3 ? (T)1/v : mode==4 ? log(v) : rsqrt(v/n+eps);
  if (mode==5 && v==0 && isinf(scale)) scale=0;
  #pragma unroll
  for (uint j=0;j<16;++j) if(j<n) z[o+j]=mode==4 ? values[j]-scale : values[j]*scale;
}

kernel void mc_rows(global const T *x, global T *z, uint4 a, uint4 b, uint rows, uint mode, T eps) {
  uint r=get_group_id(0), t=get_local_id(0), n=a.y;
  local T s[W], ss[W];
  for (; r < rows; r+=get_num_groups(0)) {
    uint i=(r/a.x)*a.w+(r%a.x)*a.z, o=(r/a.x)*b.w+(r%a.x)*b.z;
    int largest=mode==1 || mode==3 || mode==4;
    T u=largest ? MC_MIN : (T)0;
    for (uint j=t;j<n;j+=W) {
      T z=x[i+j];
      u=mode==5 ? fmax(u,fabs(z)) : largest ? fmax(u,z) : u+z;
    }
    u=mc_reduce(s,u,t,largest || mode==5);
    if (mode<3) {
      if (!t) z[r]=mode==2 ? u/n : u;
      continue;
    }
    // NOTE: keep both the mean and squared differences in range for finite rows
    T magnitude=1, origin=0;
    if (mode==5) {
      magnitude=fmax(u,sqrt(eps));
      if (magnitude==0) magnitude=1;
      origin=x[i]/magnitude;
      T sum=0;
      for(uint j=t;j<n;j+=W) sum+=x[i+j]/magnitude-origin;
      u=mc_reduce(s,sum,t,0)/n;
    }
    T v=0;
    for (uint j=t;j<n;j+=W) {
      T d=(x[i+j]/magnitude-origin)-u;
      v+=largest ? exp(d) : d*d;
    }
    v=mc_reduce(ss,v,t,0);
    T scale=mode==3 ? (T)1/v : mode==4 ? log(v) : rsqrt(v/n+(eps/magnitude)/magnitude);
    if (mode==5 && v==0 && isinf(scale)) scale=0;
    for (uint base=0;base<n;base+=W) {
      uint j=base+t;
      if (j>=n) break;
      T d=(x[i+j]/magnitude-origin)-u;
      z[o+j]=mode==3 ? exp(d)*scale : mode==4 ? d-scale : d*scale;
    }
  }
}
)";

template<real T>
constexpr auto
shape(batch_view<T> x) noexcept
{
  return cl::api::cl_uint4{ { u32(x.rows), u32(x.cols), u32(x.ld), u32(x.stride) } };
}

template<real T>
constexpr bool
dense(batch_view<T> x) noexcept
{
  return x.cols == x.ld && x.stride == x.ld * x.rows;
}

template<real T>
constexpr i32
compatible(batch_view<T> a, batch_view<T> b) noexcept
{
  if ( a.count != b.count || a.rows != b.rows || a.cols != b.cols ) return cl::invalid_value;
  return &a.data == &b.data && (a.ld != b.ld || a.stride != b.stride) ? cl::copy_overlap : 0;
}

template<u32 Op, real T, usize W>
[[nodiscard]] i32
arithmetic(plan<T, W> &p, batch_view<T> a, batch_view<T> b, batch_view<T> c) noexcept
{
  if ( i32 e = a.check(p) ) return e;
  if ( i32 e = b.check(p) ) return e;
  if ( i32 e = c.check(p) ) return e;
  if ( i32 e = compatible(a, c) ) return e;
  if ( i32 e = compatible(b, c) ) return e;
  if ( !a.size() ) return 0;
  const usize n = a.count * a.rows * a.cols;
  if ( dense(a) && dense(b) && dense(c) )
    return p.template launch<source>("mc_dense", n, a.data.storage(), b.data.storage(), c.data.storage(), u32(n), Op);
  return p.template launch<source>("mc_arithmetic", n, a.data.storage(), b.data.storage(), c.data.storage(), shape(a), shape(b), shape(c),
                                   u32(n), Op);
}

template<u32 Mode, real T, usize W>
[[nodiscard]] i32
rows(plan<T, W> &p, batch_view<T> a, batch_view<T> b, T eps = {}) noexcept
{
  if ( i32 e = a.check(p) ) return e;
  if ( i32 e = b.check(p) ) return e;
  if constexpr ( Mode >= 3 ) {
    if ( i32 e = compatible(a, b) ) return e;
  } else {
    if ( &a.data == &b.data && a.size() ) return cl::copy_overlap;
    if ( !a.cols && a.count && a.rows ) return cl::invalid_value;
  }
  if ( !a.size() ) return 0;
  const usize n = a.count * a.rows;
  if constexpr ( Mode == 3 ) {
    if ( n == 1 && a.cols > 64 * W ) {
      const usize blocks = (a.cols + 4 * W - 1) / (4 * W);
      const usize parts = blocks > 512 ? 512 : blocks;
      if ( i32 e = p.reserve(parts * 2 * sizeof(T), 2 * sizeof(T)) ) return e;
      if ( i32 e = p.template launch<source>("mc_partition_sum", parts * W, a.data.storage(), p.scratch(), u32(a.cols), 0u) ) return e;
      if ( i32 e = p.template launch<source>("mc_partition_sum", W, p.scratch(), p.scratch(true), u32(parts), 1u) ) return e;
      return p.template launch<source>("mc_probability", a.cols, a.data.storage(), b.data.storage(), p.scratch(true), u32(a.cols));
    }
  }
  if ( a.cols <= 16 )
    return p.template launch<source>("mc_short", n, a.data.storage(), b.data.storage(), shape(a), shape(b), u32(n), Mode, eps);
  const usize groups = n > max_count / W ? max_count / W : n;
  return p.template launch<source>("mc_rows", groups * W, a.data.storage(), b.data.storage(), shape(a), shape(b), u32(n), Mode, eps);
}
}      // namespace __tensor

#define MICRON_GPU_ARITHMETIC(name, op)                                                                                                    \
  template<real T, usize W> [[nodiscard]] i32 name(plan<T, W> &p, batch_view<T> a, batch_view<T> b, batch_view<T> c) noexcept              \
  {                                                                                                                                        \
    return __tensor::arithmetic<op>(p, a, b, c);                                                                                           \
  }
MICRON_GPU_ARITHMETIC(add, 0)
MICRON_GPU_ARITHMETIC(subtract, 1)
MICRON_GPU_ARITHMETIC(multiply, 2)
MICRON_GPU_ARITHMETIC(divide, 3)
#undef MICRON_GPU_ARITHMETIC

#define MICRON_GPU_ROWS(name, op)                                                                                                          \
  template<real T, usize W> [[nodiscard]] i32 name(plan<T, W> &p, batch_view<T> a, buffer<T> &out) noexcept                                \
  {                                                                                                                                        \
    return __tensor::rows<op>(p, a, batch_view(out, a.count, a.rows, 1));                                                                  \
  }
MICRON_GPU_ROWS(row_sum, 0)
MICRON_GPU_ROWS(row_max, 1)
MICRON_GPU_ROWS(row_mean, 2)
#undef MICRON_GPU_ROWS

template<real T, usize W>
[[nodiscard]] i32
softmax(plan<T, W> &p, batch_view<T> a, batch_view<T> b) noexcept
{
  return __tensor::rows<3>(p, a, b);
}

template<real T, usize W>
[[nodiscard]] i32
softmax(plan<T, W> &p, buffer<T> &a, buffer<T> &b, usize n) noexcept
{
  return softmax(p, batch_view(a, 1, 1, n), batch_view(b, 1, 1, n));
}

template<real T, usize W>
[[nodiscard]] i32
log_softmax(plan<T, W> &p, batch_view<T> a, batch_view<T> b) noexcept
{
  return __tensor::rows<4>(p, a, b);
}

template<real T, usize W>
[[nodiscard]] i32
layer_norm(plan<T, W> &p, batch_view<T> a, batch_view<T> b, __value_t<T> eps = default_eps<T>()) noexcept
{
  if ( !(eps >= 0) ) return cl::invalid_value;
  return __tensor::rows<5>(p, a, b, eps);
}
}      // namespace micron::math::quants::gpu
