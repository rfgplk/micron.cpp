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
  if (i>=n) return;
  T u=x[i], v=y[i];
  z[i]=op==0 ? u+v : op==1 ? u-v : op==2 ? u*v : u/v;
}

kernel void mc_dense_grid(global const T *x, global const T *y, global T *z, uint op, uint first, uint end) {
  for (uint i=first+get_global_id(0); i<end; i+=get_global_size(0)) {
    T u=x[i], v=y[i];
    z[i]=op==0 ? u+v : op==1 ? u-v : op==2 ? u*v : u/v;
  }
}

kernel void mc_arithmetic(global const T *x, global const T *y, global T *z, uint4 a, uint4 b, uint4 c,
                          uint op, uint first, uint end) {
  for (uint i=first+get_global_id(0); i<end; i+=get_global_size(0)) {
    T u=x[mc_index(i,a)], v=y[mc_index(i,b)];
    z[mc_index(i,c)]=op==0 ? u+v : op==1 ? u-v : op==2 ? u*v : u/v;
  }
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

inline int mc_shift(T magnitude) {
#if MC_BITS == 32
  int e=as_uint(magnitude)>>23;
  if (e>0 && e<255) return 127-e;
#else
  int e=as_ulong(magnitude)>>52;
  if (e>0 && e<2047) return 1023-e;
#endif
  return magnitude>0 && isfinite(magnitude) ? -ilogb(magnitude) : 0;
}
// NOTE: zero selects ldexp when the exact scale or its reciprocal would be subnormal
inline T mc_factor(int shift) {
#if MC_BITS == 32
  return shift>=-126 && shift<=126 ? as_float((uint)(shift+127)<<23) : (T)0;
#else
  return shift>=-1022 && shift<=1022 ? as_double((ulong)(shift+1023)<<52) : (T)0;
#endif
}
inline T mc_rescale(T x, int shift, T factor) {
  return factor!=0 ? x*factor : ldexp(x,shift);
}
inline T mc_mean(T sum, uint n, T magnitude, int shift) {
  T mean=sum/n;
  if (!isfinite(mean)) return mean;
  T bound=mc_rescale(magnitude,shift,mc_factor(shift));
  return mc_rescale(clamp(mean,-bound,bound),-shift,mc_factor(-shift));
}
inline void mc_accumulate(T term, T *sum, T *err) {
  T d=term-*err, next=*sum+d;
  *err=(next-*sum)-d;
  *sum=next;
}
inline T mc_delta(T x, T peak) {
  return x==peak && peak!=MC_MIN ? (T)0 : x==MC_MIN ? MC_MIN : x-peak;
}
inline T mc_scale(T v, uint mode, uint n, T eps) {
  if (mode==3) return v==0 ? (T)0 : (T)1/v;
  if (mode==4) return v==0 ? (T)0 : log(v);
  return v==0 && eps==0 ? (T)0 : rsqrt(v/n+eps);
}

// NOTE: each pass reduces at most sixty four items per lane
// NOTE: layout holds the group offset and partitions per row followed by input width and phase
kernel void mc_partition(global const T *x, global T *data, global T *stats, global T *out, uint4 a,
                         uint4 layout, uint src, uint dst, uint mode, T eps) {
  uint g=layout.x+get_group_id(0), parts=layout.y, width=layout.z, phase=layout.w;
  uint r=g/parts, start=(g%parts)*(64*W), end=min(width,start+64*W), t=get_local_id(0);
  uint i=mc_index(r*a.y,a);
  int raw=width==a.y, largest=!phase && mode!=0, scaled=mode==2 || mode==5;
  global const T *values=raw ? x+i : data+src+r*width;
  stats+=4*r;
  local T s[W];
  T sum=largest && !scaled ? MC_MIN : (T)0, error=0;
  for (uint base=start; base<end; base+=W) {
    uint j=base+t;
    if (j<end) {
      T v=values[j];
      if (largest) sum=fmax(sum,scaled ? fabs(v) : v);
      else if (!phase) sum+=v;
      else {
        if (raw) {
          if (scaled) {
            v=ldexp(v,(int)stats[0]);
            if (mode==5) v-=stats[1];
            if (phase==2) { v-=stats[2]; v*=v; }
          } else v=exp(mc_delta(v,stats[0]));
        }
        if (mode==2 && !isfinite(stats[1])) sum+=v;
        else mc_accumulate(v,&sum,&error);
      }
    }
  }
  sum=mc_reduce(s,sum,t,largest);
  if (t) return;
  if (parts>1) data[dst+g]=sum;
  else if (mode<2) out[r]=mode==1 && isnan(x[i]) ? x[i] : sum;
  else if (!phase) {
    if (scaled) {
      int shift=mc_shift(fmax(sum,sqrt(eps)));
      stats[0]=(T)shift;
      stats[1]=mode==5 ? ldexp(x[i],shift) : sum;
    } else stats[0]=sum;
  } else if (mode==2) out[r]=mc_mean(sum,a.y,stats[1],(int)stats[0]);
  else if (mode!=5) stats[1]=mc_scale(sum,mode,a.y,0);
  else if (phase==1) stats[2]=sum/a.y;
  else stats[3]=mc_scale(sum,mode,a.y,ldexp(eps,2*(int)stats[0]));
}

kernel void mc_normalize(global const T *x, global T *y, global const T *stats, uint4 a, uint4 b,
                         uint mode, uint first, uint end) {
  for (uint i=first+get_global_id(0); i<end; i+=get_global_size(0)) {
    global const T *s=stats+4*(i/a.y);
    T v=x[mc_index(i,a)];
    if (mode==5) v=((ldexp(v,(int)s[0])-s[1])-s[2])*s[3];
    else {
      T d=mc_delta(v,s[0]);
      v=mode==3 ? exp(d)*s[1] : d-s[1];
    }
    y[mc_index(i,b)]=v;
  }
}

// NOTE: keep short rows in registers and avoid workgroup barriers
inline void mc_short_row(global const T *x, global T *z, uint4 a, uint4 b, uint mode, T eps, uint r) {
  uint n=a.y;
  uint i=(r/a.x)*a.w+(r%a.x)*a.z, o=(r/a.x)*b.w+(r%a.x)*b.z;
  int largest=mode==1 || mode==3 || mode==4;
  T u=largest ? MC_MIN : (T)0, v=0, magnitude=0;
  T values[16];
  #pragma unroll
  for (uint j=0;j<16;++j) if(j<n) {
    values[j]=x[i+j];
    if (mode==2 || mode==5) magnitude=fmax(magnitude,fabs(values[j]));
    else u=largest ? fmax(u,values[j]) : u+values[j];
  }
  if(mode<2) { z[r]=mode==1 && isnan(values[0]) ? values[0] : u; return; }
  if(mode==2 || mode==5) {
    int shift=mc_shift(fmax(magnitude,sqrt(eps)));
    T factor=mc_factor(shift);
    T origin=mode==5 ? mc_rescale(values[0],shift,factor) : (T)0;
    #pragma unroll
    for (uint j=0;j<16;++j) if(j<n) { values[j]=mc_rescale(values[j],shift,factor)-origin; u+=values[j]; }
    if (mode==2) { z[r]=mc_mean(u,n,magnitude,shift); return; }
    u/=n;
    eps=mc_rescale(eps,2*shift,mc_factor(2*shift));
  }
  #pragma unroll
  for (uint j=0;j<16;++j) if(j<n) {
    T d=largest ? mc_delta(values[j],u) : values[j]-u;
    T term=largest ? exp(d) : d*d;
    values[j]=mode==3 ? term : d;
    v+=term;
  }
  T scale=mc_scale(v,mode,n,eps);
  #pragma unroll
  for (uint j=0;j<16;++j) if(j<n) z[o+j]=mode==4 ? values[j]-scale : values[j]*scale;
}

kernel void mc_short(global const T *x, global T *z, uint4 a, uint4 b, uint mode, T eps, uint first, uint end) {
  for (uint r=first+get_global_id(0); r<end; r+=get_global_size(0)) mc_short_row(x,z,a,b,mode,eps,r);
}
kernel void mc_rows(global const T *x, global T *z, uint4 a, uint4 b, uint first, uint mode, T eps) {
  uint r=first+get_group_id(0), t=get_local_id(0), n=a.y;
  local T s[W], ss[W];
  uint i=(r/a.x)*a.w+(r%a.x)*a.z, o=(r/a.x)*b.w+(r%a.x)*b.z;
  int scaled=mode==2 || mode==5;
  T u=mode && !scaled ? MC_MIN : (T)0;
  for (uint base=0;base<n;base+=W) {
    uint j=base+t;
    if (j>=n) break;
    T value=x[i+j];
    u=scaled ? fmax(u,fabs(value)) : mode ? fmax(u,value) : u+value;
  }
  u=mc_reduce(s,u,t,mode!=0);
  if (mode<2) {
    if (!t) z[r]=mode==1 && isnan(x[i]) ? x[i] : u;
    return;
  }
  // NOTE: power of two scaling preserves differences between adjacent values
  int shift=0;
  T origin=0, factor=1;
  if (scaled) {
    shift=mc_shift(fmax(u,sqrt(eps)));
    factor=mc_factor(shift);
    if (mode==5) {
      origin=mc_rescale(x[i],shift,factor);
      barrier(CLK_GLOBAL_MEM_FENCE);
    }
    T sum=0, error=0;
    for (uint base=0;base<n;base+=W) {
      uint j=base+t;
      if (j>=n) break;
      T d=mc_rescale(x[i+j],shift,factor)-origin;
      if (isfinite(u)) mc_accumulate(d,&sum,&error);
      else sum+=d;
    }
    sum=mc_reduce(s,sum,t,0);
    if (mode==2) {
      if (!t) z[r]=mc_mean(sum,n,u,shift);
      return;
    }
    u=sum/n;
  }
  T v=0, error=0;
  for (uint base=0;base<n;base+=W) {
    uint j=base+t;
    if (j>=n) break;
    T d=scaled ? (mc_rescale(x[i+j],shift,factor)-origin)-u : mc_delta(x[i+j],u);
    mc_accumulate(scaled ? d*d : exp(d),&v,&error);
  }
  v=mc_reduce(ss,v,t,0);
  T scale=mc_scale(v,mode,n,mc_rescale(eps,2*shift,mc_factor(2*shift)));
  for (uint base=0;base<n;base+=W) {
    uint j=base+t;
    if (j>=n) break;
    T d=scaled ? (mc_rescale(x[i+j],shift,factor)-origin)-u : mc_delta(x[i+j],u);
    z[o+j]=mode==3 ? exp(d)*scale : mode==4 ? d-scale : d*scale;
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

inline constexpr usize max_groups = 16384, max_elements = 1u << 24;

template<real T, usize W, class... Args>
[[nodiscard]] i32
map(plan<T, W> &p, const char *entry, usize n, const Args &...args) noexcept
{
  constexpr usize grid = max_groups * W;
  constexpr usize chunk = grid * 64 < max_elements ? grid * 64 : max_elements;
  for ( usize first = 0; first < n; first += chunk ) {
    const usize count = n - first < chunk ? n - first : chunk;
    if ( i32 e = p.template launch<source>(entry, count < grid ? count : grid, args..., u32(first), u32(first + count)) ) return e;
  }
  return 0;
}

template<u32 Op, real T, usize W>
[[nodiscard]] i32
arithmetic(plan<T, W> &p, batch_view<T> a, batch_view<T> b, batch_view<T> c) noexcept
{
  if ( i32 e = a.read(p) ) return e;
  if ( i32 e = b.read(p) ) return e;
  if ( i32 e = c.write(p) ) return e;
  if ( i32 e = compatible(a, c) ) return e;
  if ( i32 e = compatible(b, c) ) return e;
  if ( !a.size() ) return 0;
  const usize n = a.count * a.rows * a.cols;
  if ( dense(a) && dense(b) && dense(c) ) {
    if ( n <= max_groups * W )
      return p.template launch<source>("mc_dense", n, a.data.storage(), b.data.storage(), c.data.storage(), u32(n), Op);
    return map(p, "mc_dense_grid", n, a.data.storage(), b.data.storage(), c.data.storage(), Op);
  }
  return map(p, "mc_arithmetic", n, a.data.storage(), b.data.storage(), c.data.storage(), shape(a), shape(b), shape(c), Op);
}

// NOTE: disjoint scratch regions alternate until each row has a single partial
template<u32 Mode, real T, usize W>
[[nodiscard]] i32
wide(plan<T, W> &p, batch_view<T> a, batch_view<T> b, T eps) noexcept
{
  constexpr usize tile = W * 64, limit = max_elements / tile < max_groups ? max_elements / tile : max_groups;
  constexpr u32 phases = Mode < 2 ? 1 : Mode == 5 ? 3 : 2;
  const usize n = a.count * a.rows, blocks = (a.cols + tile - 1) / tile;
  const usize split = n * blocks, extra = blocks > tile ? n * ((blocks + tile - 1) / tile) : 0;
  if ( i32 e = p.reserve((split + extra) * sizeof(T), 4 * n * sizeof(T)) ) return e;
  for ( u32 phase = 0; phase < phases; ++phase ) {
    usize width = a.cols, src = split;
    while ( width > 1 ) {
      const usize parts = (width + tile - 1) / tile, groups = n * parts;
      const usize dst = src ? 0 : split;
      for ( usize first = 0; first < groups; first += limit ) {
        const usize count = groups - first < limit ? groups - first : limit;
        const cl::api::cl_uint4 layout{ { u32(first), u32(parts), u32(width), phase } };
        if ( i32 e = p.template launch<source>("mc_partition", count * W, a.data.storage(), p.scratch(), p.scratch(true), b.data.storage(),
                                               shape(a), layout, u32(src), u32(dst), Mode, eps) )
          return e;
      }
      width = parts;
      src = dst;
    }
  }
  if constexpr ( Mode < 3 ) return 0;
  return map(p, "mc_normalize", n * a.cols, a.data.storage(), b.data.storage(), p.scratch(true), shape(a), shape(b), Mode);
}

template<u32 Mode, real T, usize W>
[[nodiscard]] i32
rows(plan<T, W> &p, batch_view<T> a, batch_view<T> b, T eps = {}) noexcept
{
  if ( i32 e = a.read(p) ) return e;
  if ( i32 e = b.write(p) ) return e;
  if constexpr ( Mode >= 3 ) {
    if ( i32 e = compatible(a, b) ) return e;
  } else {
    if ( &a.data == &b.data && a.size() ) return cl::copy_overlap;
    if ( !a.cols && a.count && a.rows ) return cl::invalid_value;
  }
  if ( !a.size() ) return 0;
  const usize n = a.count * a.rows;
  if ( a.cols <= 16 ) return map(p, "mc_short", n, a.data.storage(), b.data.storage(), shape(a), shape(b), Mode, eps);
  if ( a.cols > 512 * W || (n == 1 && a.cols > 64 * W) ) return wide<Mode>(p, a, b, eps);
  const usize limit = max_elements / a.cols < max_groups ? max_elements / a.cols : max_groups;
  for ( usize first = 0; first < n; first += limit ) {
    const usize groups = n - first < limit ? n - first : limit;
    if ( i32 e
         = p.template launch<source>("mc_rows", groups * W, a.data.storage(), b.data.storage(), shape(a), shape(b), u32(first), Mode, eps) )
      return e;
  }
  return 0;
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
