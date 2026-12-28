//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../compute/device.hpp"
#include "../../statistics.hpp"

namespace micron::math::statistics::gpu
{
using compute::gpu::__value_t;
using compute::gpu::buffer;
using compute::gpu::element;
using compute::gpu::plan;
using compute::gpu::real;

namespace __impl
{
// NOTE: scale before centering to keep intermediate powers finite
template<bool Paired>
inline constexpr auto source
    = parallel::gpu::__kernel_text(fixed_string(Paired ? "#define PAIRED 1\n" : "#define PAIRED 0\n"), fixed_string(R"(
// NOTE: keep the residual separate until the last reduction including between groups
typedef struct { T4 sum, correction; } mc_acc;

inline mc_acc mc_add(mc_acc x, T4 v) {
  T4 next=x.sum+v;
  x.correction+=select((v-next)+x.sum,(x.sum-next)+v,fabs(x.sum)>=fabs(v));
  x.sum=next;
  return x;
}

inline mc_acc mc_merge(mc_acc x, mc_acc y, uint phase) {
  if (!phase) x.sum=fmax(x.sum,y.sum);
  else {
    x=mc_add(x,y.sum);
    x.correction+=y.correction;
  }
  return x;
}

inline mc_acc mc_fold(local mc_acc *s, mc_acc x, uint t, uint phase) {
  s[t]=x;
  for (uint d=W/2; d; d>>=1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (t<d) {
      x=mc_merge(x,s[t+d],phase);
      if(d>1) s[t]=x;
    }
  }
  return x;
}

inline T mc_bound(T v) { return isfinite(v) ? fabs(v) : (T)INFINITY; }
inline T mc_exponent(T v) { return v!=0 && isfinite(v) ? (T)ilogb(v) : (T)0; }

inline void mc_record(global T4 *result,global const T *x,global const T *y,uint n,uint phase,T4 z) {
  if (!phase) {
    T a=mc_exponent(z.x), b=mc_exponent(z.y);
    result[0]=(T4)(a,b,z.z!=0 ? (T)0 : ldexp(x[0],-(int)a), !PAIRED || z.w!=0 ? (T)0 : ldexp(y[0],-(int)b));
    result[1]=(T4)(0,0,!isfinite(z.x)||!isfinite(z.y),0);
  } else if (phase==1) result[1]=(T4)(z.x/n,z.y/n,result[1].z,0);
  else result[2]=z;
}

inline mc_acc mc_partial(global const T *x, global const T *y, local mc_acc *s,
                         global const T4 *result, uint n, uint phase) {
  uint t=get_local_id(0), start=get_global_id(0), step=get_global_size(0);
  mc_acc part={0,0};
  if (!phase) {
    for (uint i=start; i<n; i+=step) {
      T u=x[i], v=PAIRED ? y[i] : (T)0;
      part.sum=fmax(part.sum,(T4)(mc_bound(u),mc_bound(v),signbit(u)!=signbit(x[0]),PAIRED && signbit(v)!=signbit(y[0])));
    }
  } else {
    T4 scale=result[0], offset=phase==2 ? result[1] : (T4)0;
    for (uint i=start; i<n; i+=step) {
      T a=(ldexp(x[i],-(int)scale.x)-scale.z)-offset.x;
      T b=PAIRED ? (ldexp(y[i],-(int)scale.y)-scale.w)-offset.y : (T)0;
      T aa=a*a;
      T4 z=phase==1 ? (T4)(a,b,0,0) : PAIRED ? (T4)(aa,b*b,a*b,0) : (T4)(fabs(a),aa,aa*a,aa*aa);
      part=mc_add(part,z);
    }
  }
  return mc_fold(s,part,t,phase);
}

kernel void mc_single(global const T *x,global const T *y,global T4 *result,uint n) {
  local mc_acc s[W];
  for (uint phase=0;phase<3;++phase) {
    mc_acc total=mc_partial(x,y,s,result,n,phase);
    if(!get_local_id(0)) mc_record(result,x,y,n,phase,total.sum+total.correction);
    barrier(CLK_GLOBAL_MEM_FENCE | CLK_LOCAL_MEM_FENCE);
  }
}

kernel void mc_pass(global const T *x, global const T *y, global mc_acc *blocks,
                    global const T4 *result, uint n, uint phase) {
  local mc_acc s[W];
  mc_acc total=mc_partial(x,y,s,result,n,phase);
  if (!get_local_id(0)) blocks[get_group_id(0)]=total;
}

kernel void mc_finish(global const T *x, global const T *y, global const mc_acc *blocks,
                      global T4 *result, uint n, uint phase, uint groups) {
  uint t=get_local_id(0);
  mc_acc part={0,0};
  for (uint i=t;i<groups;i+=W) part=mc_merge(part,blocks[i],phase);
  local mc_acc s[W];
  mc_acc z=mc_fold(s,part,t,phase);
  if (t) return;
  mc_record(result,x,y,n,phase,z.sum+z.correction);
}
)"));

template<bool Paired, real T, usize W>
[[nodiscard]] i32
evaluate(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, usize n, T (&result)[12]) noexcept
{
  if ( i32 e = p.read(n, x, y) ) return e;
  if ( !n ) return 0;
  const usize blocks = (n + 4 * W - 1) / (4 * W);
  const u32 groups = blocks > 256 ? 256 : u32(blocks);
  if ( i32 e = p.reserve(n <= 32 * W ? 0 : groups * 8 * sizeof(T), sizeof(result)) ) return e;
  if ( n <= 32 * W ) {
    if ( i32 e = p.template launch<source<Paired>>("mc_single", W, x.storage(), y.storage(), p.scratch(true), u32(n)) ) return e;
    return p.device().read(p.scratch(true), result, sizeof(result));
  }
  for ( u32 phase = 0; phase < 3; ++phase ) {
    if ( i32 e
         = p.template launch<source<Paired>>("mc_pass", groups * W, x.storage(), y.storage(), p.scratch(), p.scratch(true), u32(n), phase) )
      return e;
    if ( i32 e = p.template launch<source<Paired>>("mc_finish", W, x.storage(), y.storage(), p.scratch(), p.scratch(true), u32(n), phase,
                                                   groups) )
      return e;
  }
  return p.device().read(p.scratch(true), result, sizeof(result));
}

// NOTE: each bin fits in a uint since input counts are bounded by max_count
inline constexpr char histogram_source[] = R"(
#if MC_FLOAT
#if MC_BITS == 32
#define MC_EPS 0x1p-23f
#define MC_FRAC 23
#define mc_bits(x) ((ulong)as_uint(x))
#else
#define MC_EPS 0x1p-52
#define MC_FRAC 52
#define mc_bits(x) as_ulong(x)
#endif
inline uint mc_power(ulong x) {
  return (uint)((x&((1UL<<(MC_BITS-1))-1))>>MC_FRAC);
}
inline int mc_tiny(T x) {
  ulong mag=mc_bits(x)&((1UL<<(MC_BITS-1))-1);
  return mag && mag<(1UL<<MC_FRAC);
}
// NOTE: keep the full weighted significand and forty additional alignment bits
inline ulong2 mc_weight(ulong bits, uint weight, uint exponent, uint subtract) {
  uint power=mc_power(bits), d=exponent-max(1u,power);
  ulong m=(bits&((1UL<<MC_FRAC)-1)) | ((ulong)(power!=0)<<MC_FRAC);
  // Split at bit 24 to avoid 64-bit mul_hi on Intel. The two products
  // need at most 55 and 60 bits respectively, including the carry.
  ulong low=(m&0xffffffUL)*weight;
  ulong hi=(m>>24)*weight+(low>>24), lo=low<<40;
  if ((bits>>(MC_BITS-1))!=subtract) { hi=~hi+(lo==0); lo=-lo; }
  if (!d) return (ulong2)(lo,hi);
  if (d<64) return (ulong2)((lo>>d)|(hi<<(64-d)),as_ulong(as_long(hi)>>d));
  return (ulong2)(as_ulong(as_long(hi)>>min(d-64,63u)),as_ulong(as_long(hi)>>63));
}
inline ulong2 mc_sum(ulong2 x, ulong2 y) {
  ulong2 z=x+y;
  z.y+=z.x<x.x;
  return z;
}
// NOTE: compare bins times sample against the exact weighted boundary
inline int mc_at_least(T x, T lo, T hi, uint bins, uint k) {
  ulong a=mc_bits(x), b=mc_bits(lo), c=mc_bits(hi);
  uint e=max(max(mc_power(a),1u),max(mc_power(b),mc_power(c)));
  ulong2 v=mc_sum(mc_weight(a,bins,e,0),mc_weight(b,bins-k,e,1));
  return as_long(mc_sum(v,mc_weight(c,k,e,1)).y)>=0;
}
inline uint mc_bin(T x, T lo, T hi, uint bins, T pos) {
  T error=(T)(16*MC_EPS)*bins;
  if (error<(T)0.5f && isfinite(pos)) {
    T boundary=rint(pos);
    if (fabs(pos-boundary)>error) return (uint)pos;
    uint k=(uint)boundary;
    if (!k || k>=bins) return k ? bins-1 : 0;
    return k-!mc_at_least(x,lo,hi,bins,k);
  }
  uint l=0, h=bins;
  while (l+1<h) {
    uint k=l+(h-l)/2;
    if (mc_at_least(x,lo,hi,bins,k)) l=k;
    else h=k;
  }
  return l;
}
#endif
kernel void mc_histogram(global const T *x, uint n, global uint *c, uint bins, T lo, T hi) {
  uint t=get_local_id(0);
  local uint block[1024];
  int small=bins<=1024;
  if (small) {
    for(uint i=t;i<bins;i+=W) block[i]=0;
    barrier(CLK_LOCAL_MEM_FENCE);
  }
#if MC_FLOAT
  T scale=isfinite(hi-lo) ? (T)1 : (T)0.5f;
  T start=scale*lo, width=scale*hi-start;
  mc_key_t first=mc_order_key(MC_REPR(lo)), last=mc_order_key(MC_REPR(hi));
  int fast=isnormal(width) && !mc_tiny(lo) && !mc_tiny(hi);
#endif
  for(uint i=get_global_id(0);i<n;i+=get_global_size(0)) {
    T v=x[i];
#if MC_FLOAT
    mc_key_t key=mc_order_key(MC_REPR(v));
    if (key<first || key>=last) continue;
    // Use the exact boundary search when a driver can flush an operand
    // or an intermediate difference to zero.
    T delta=scale*v-start;
    T pos=fast && isnormal(delta) && !mc_tiny(v) ? (delta/width)*bins : (T)NAN;
    uint j=key==first ? 0 : mc_bin(v,lo,hi,bins,pos);
#else
    if ((ulong)v>=bins) continue;
    uint j=(uint)v;
#endif
    if (small) atomic_inc(block+j);
    else atomic_inc(c+j);
  }
  if (small) {
    barrier(CLK_LOCAL_MEM_FENCE);
    for(uint j=t;j<bins;j+=W) if (block[j]) atomic_add(c+j,block[j]);
  }
}
kernel void mc_widen(global const uint *c,global ulong *out,uint bins) {
  uint i=get_global_id(0);
  if(i<bins) out[i]=c[i];
}
)";

template<element T, usize W>
[[nodiscard]] i32
count(plan<T, W> &p, const buffer<T> &x, usize n, buffer<u64> &out, usize bins, T lo, T hi) noexcept
{
  if ( i32 e = p.read(n, x) ) return e;
  if ( i32 e = p.write(bins, out) ) return e;
  if ( !bins ) return 0;
  if constexpr ( is_same_v<T, u64> )
    if ( &x == &out ) return cl::copy_overlap;
  if ( !n || !(hi > lo) ) return p.device().fill(out.storage(), u64(0), bins * sizeof(u64));
  if ( i32 e = p.reserve(bins * sizeof(u32)) ) return e;
  if ( i32 e = p.device().fill(p.scratch(), u32(0), bins * sizeof(u32)) ) return e;
  const usize groups = (n + 8 * W - 1) / (8 * W);
  if ( i32 e = p.template launch<histogram_source>("mc_histogram", (groups > 512 ? 512 : groups) * W, x.storage(), u32(n), p.scratch(),
                                                   u32(bins), lo, hi) )
    return e;
  return p.template launch<histogram_source>("mc_widen", bins, p.scratch(), out.storage(), u32(bins));
}
}      // namespace __impl

template<real T, usize W>
[[nodiscard]] i32
central_moments(plan<T, W> &p, const buffer<T> &x, usize n, sample_moments<T> &out) noexcept
{
  T r[12]{};
  if ( i32 e = __impl::evaluate<false>(p, x, x, n, r) ) return e;
  out = r[6] ? sample_moments<T>{} : sample_moments<T>{ n, int(r[0]), r[8], r[9], r[10], r[11] };
  return 0;
}

template<real T, usize W>
[[nodiscard]] i32
moments(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, usize n, paired_moments<T> &out) noexcept
{
  T r[12]{};
  if ( i32 e = __impl::evaluate<true>(p, x, y, n, r) ) return e;
  out = r[6] ? paired_moments<T>{} : paired_moments<T>{ n, int(r[0]), int(r[1]), r[2], r[3], r[4], r[5], r[8], r[9], r[10] };
  return 0;
}

template<real T, usize W>
[[nodiscard]] i32
histogram(plan<T, W> &p, const buffer<T> &x, usize n, __value_t<T> lo, __value_t<T> hi, buffer<u64> &out, usize bins) noexcept
{
  if ( !ieee::is_finite(lo) || !ieee::is_finite(hi) ) hi = lo;
  return __impl::count(p, x, n, out, bins, lo, hi);
}

template<element T, usize W>
  requires(!real<T>)
[[nodiscard]] i32
bincount(plan<T, W> &p, const buffer<T> &x, usize n, buffer<u64> &out, usize bins) noexcept
{
  return __impl::count(p, x, n, out, bins, T(0), T(1));
}
}      // namespace micron::math::statistics::gpu
