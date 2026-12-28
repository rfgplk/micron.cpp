//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../parallel/gpu/scan.hpp"
#include "../../compute/device.hpp"

namespace micron::math::integrate::gpu
{
using compute::gpu::__value_t;
using compute::gpu::buffer;
using compute::gpu::plan;
using compute::gpu::real;

namespace __samples
{
template<bool Simpson, bool Irregular>
inline constexpr auto source
    = parallel::gpu::__kernel_text(parallel::gpu::__scan::__source,
                                   fixed_string(Simpson ? "\n#define MC_SIMPSON 1\n" : "\n#define MC_SIMPSON 0\n"),
                                   fixed_string(Irregular ? "#define MC_IRREGULAR 1\n" : "#define MC_IRREGULAR 0\n"), fixed_string(R"(
inline T trap(global const T *x, global const T *y, uint i, T dx) {
  T sum=y[i]+y[i+1];
#if MC_IRREGULAR
  T width=x[i+1]-x[i];
  if (!isfinite(width)) return (x[i+1]*(T)0.5f-x[i]*(T)0.5f)*sum;
#else
  T width=dx;
#endif
  if (!isfinite(sum)) return width*(y[i]*(T)0.5f+y[i+1]*(T)0.5f);
  return fabs(width)>1 ? (width*(T)0.5f)*sum : width*(sum*(T)0.5f);
}
#if MC_SIMPSON
inline T panel(global const T *x, global const T *y, uint i, T dx) {
  T left=y[i], mid=y[i+1], right=y[i+2];
#if !MC_IRREGULAR
  T sum=fma((T)4,mid,left)+right;
  if (isfinite(sum)) return fabs(dx)>1 ? (dx/(T)3)*sum : dx*(sum/(T)3);
  return dx*((left*(T)0.125f+mid*(T)0.5f+right*(T)0.125f)/(T)3)*8;
#else
  T a=x[i+1]-x[i], b=x[i+2]-x[i+1], h=x[i+2]-x[i];
  if (!a || !b || !h) return 0;
  // NOTE: use divided differences to avoid squaring the panel width
  T sum=2*(left+mid+right);
  if (mid!=left) sum=fma(b/a,mid-left,sum);
  if (mid!=right) sum=fma(a/b,mid-right,sum);
  if (isfinite(h) && isfinite(sum) && isfinite(a) && isfinite(b)) return fabs(h)>1 ? (h/(T)6)*sum : h*(sum/(T)6);
  // NOTE: align the weighted terms before summation for extreme spacing or ordinates
  int ea=0, eb=0, eh=0, el=0, er=0;
  if (!isfinite(a)) { a=x[i+1]*(T)0.5f-x[i]*(T)0.5f; ea=1; }
  if (!isfinite(b)) { b=x[i+2]*(T)0.5f-x[i+1]*(T)0.5f; eb=1; }
  if (!isfinite(h)) { h=x[i+2]*(T)0.5f-x[i]*(T)0.5f; eh=1; }
  T dl=mid-left, dr=mid-right;
  if (!isfinite(dl)) { dl=mid*(T)0.5f-left*(T)0.5f; el=1; }
  if (!isfinite(dr)) { dr=mid*(T)0.5f-right*(T)0.5f; er=1; }
  int e;
  a=frexp(a,&e); ea+=e;
  b=frexp(b,&e); eb+=e;
  h=frexp(h,&e); eh+=e;
  dl=frexp(dl,&e)*(b/a); el+=e+eb-ea;
  dr=frexp(dr,&e)*(a/b); er+=e+ea-eb;
  T peak=fmax(fabs(left),fmax(fabs(mid),fabs(right)));
  int em=peak!=0 ? ilogb(peak) : 0;
  int shift=max(em,max(dl!=0 ? el : em,dr!=0 ? er : em));
  sum=2*(ldexp(left,-shift)+ldexp(mid,-shift)+ldexp(right,-shift));
  sum+=ldexp(dl,el-shift)+ldexp(dr,er-shift);
  return ldexp(h*(sum/(T)6),eh+shift);
#endif
}
#endif
inline void reduce(local T *s, T v, global T *out) {
  uint t = get_local_id(0);
  s[t] = v;
  for (uint d = W/2; d; d >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (t < d) s[t] += s[t+d];
  }
  if (!t) out[get_group_id(0)] = s[0];
}
kernel void mc_integrate(global const T *x, global const T *y, global T *out, uint n, T dx) {
  local T s[W];
  T sum = 0;
  const uint step = 1 + MC_SIMPSON;
  for (uint i = get_global_id(0)*step; i < n-1; i += get_global_size(0)*step) {
#if MC_SIMPSON
    sum += i+2 < n ? panel(x,y,i,dx) : trap(x,y,i,dx);
#else
    sum += trap(x,y,i,dx);
#endif
  }
  reduce(s, sum, out);
}
kernel void mc_integrate_finish(global const T *src, global T *out, uint n) {
  local T s[W];
  T sum = 0;
  for (uint i = get_local_id(0); i < n; i += W) sum += src[i];
  reduce(s, sum, out);
}
// NOTE: odd simpson prefixes include the trailing trapezoid only once
kernel void mc_areas(global const T *x, global const T *y, global T *a, global T *totals, uint n, T dx) {
  uint lane = get_local_id(0), g = get_group_id(0);
  local T banks[2*W], previous;
  T seed = 0;
  for (uint base = 4*W*g; base<n; base += 4*W) {
    uint i = base+4*lane;
    T t0 = i+1<n ? trap(x,y,i,dx) : 0;
    T t2 = i+3<n ? trap(x,y,i+2,dx) : 0;
#if MC_SIMPSON
    T p0 = i+2<n ? panel(x,y,i,dx) : 0;
    T p2 = i+4<n ? panel(x,y,i+2,dx) : 0;
#else
    T p0 = i+2<n ? t0+trap(x,y,i+1,dx) : 0;
    T p2 = i+4<n ? t2+trap(x,y,i+3,dx) : 0;
#endif
    T carry = mc_prefix_offset(banks,p0+p2) + seed;
    if (get_num_groups(0)==1) barrier(CLK_GLOBAL_MEM_FENCE);
    if (lane==W-1) {
      if (g+1<get_num_groups(0)) totals[g] = carry + (p0+p2);
      else previous = carry + (p0+p2);
    }
    T4 v = (T4)(carry,carry+t0,carry+p0,(carry+p0)+t2);
    if (i+4<=n) vstore4(v,0,a+i);
    else for(uint k=0;k<4;++k) if(i+k<n) a[i+k] = v[k];
    if (get_num_groups(0)>1 || base+4*W>=n) break;
    barrier(CLK_LOCAL_MEM_FENCE);
    seed = previous;
  }
}
kernel void mc_accumulate(global const T *a, global const T *totals, global T *out, uint n) {
  uint i = 4*get_global_id(0), g = get_group_id(0);
  // This pass only runs with multiple groups. Keep even a speculative
  // group-zero load in bounds on drivers that flatten the conditional.
  T v = totals[max(g, 1u) - 1];
  if (!g) v = 0;
  if (i+4<=n) vstore4(vload4(0,a+i)+v,0,out+i);
  else for(uint k=0;k<4;++k) if(i+k<n) out[i+k] = a[i+k]+v;
}
)"));

template<bool Simpson, bool Irregular, real T, usize W>
[[nodiscard]] i32
total(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, usize n, T dx, T &out) noexcept
{
  if ( i32 e = p.read(n, x, y) ) return e;
  if ( n < 2 ) {
    out = T{};
    return 0;
  }
  const usize count = Simpson ? n / 2 : n - 1;
  const usize blocks = (count + 4 * W - 1) / (4 * W);
  const u32 groups = count <= 32 * W ? 1 : static_cast<u32>(blocks > 1024 ? 1024 : blocks);
  if ( i32 e = p.reserve(groups * sizeof(T), sizeof(T)) ) return e;
  if ( i32 e = p.template launch<source<Simpson, Irregular>>("mc_integrate", groups * W, x.storage(), y.storage(), p.scratch(groups == 1),
                                                             static_cast<u32>(n), dx) )
    return e;
  if ( groups > 1 )
    if ( i32 e = p.template launch<source<Simpson, Irregular>>("mc_integrate_finish", W, p.scratch(), p.scratch(true), groups) ) return e;
  return p.device().read(p.scratch(true), &out, sizeof(T));
}

template<bool Simpson, bool Irregular, real T, usize W>
[[nodiscard]] i32
cumulative(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, buffer<T> &out, usize n, T dx) noexcept
{
  namespace scan = parallel::gpu::__scan;
  if ( !n ) return 0;
  if ( i32 e = p.read(n, x, y) ) return e;
  if ( i32 e = p.write(n, out) ) return e;
  if ( n == 1 ) return p.device().fill(out.storage(), T{}, sizeof(T));
  const auto length = static_cast<u32>(n);
  const u32 groups = scan::__groups<W>(length), count = groups - 1;
  const usize space = count + scan::__space<W>(count);
  if ( i32 e = p.reserve(count ? n * sizeof(T) : 0, space * sizeof(T)) ) return e;
  const auto &areas = count ? p.scratch() : out.storage();
  const auto &totals = count ? p.scratch(true) : out.storage();
  if ( i32 e = p.template launch<source<Simpson, Irregular>>("mc_areas", groups * W, x.storage(), y.storage(), areas, totals, length, dx) )
    return e;
  if ( !count ) return 0;
  if ( count > 1 )
    if ( i32 e = scan::__level<false>(p, totals, totals, totals, count, 0, count, T{}, scan::__mode::inclusive) ) return e;
  return p.template launch<source<Simpson, Irregular>>("mc_accumulate", groups * W, areas, totals, out.storage(), length);
}
}      // namespace __samples

template<real T, usize W>
[[nodiscard]] i32
trapezoid(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, usize n, T &result) noexcept
{
  return __samples::total<false, true>(p, x, y, n, T{}, result);
}

template<real T, usize W>
[[nodiscard]] i32
trapezoid(plan<T, W> &p, const buffer<T> &y, usize n, __value_t<T> dx, T &result) noexcept
{
  return __samples::total<false, false>(p, y, y, n, dx, result);
}

template<real T, usize W>
[[nodiscard]] i32
integrate_samples(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, usize n, T &result) noexcept
{
  return __samples::total<false, true>(p, x, y, n, T{}, result);
}

template<real T, usize W>
[[nodiscard]] i32
simpson(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, usize n, T &result) noexcept
{
  return __samples::total<true, true>(p, x, y, n, T{}, result);
}

template<real T, usize W>
[[nodiscard]] i32
simpson(plan<T, W> &p, const buffer<T> &y, usize n, __value_t<T> dx, T &result) noexcept
{
  return __samples::total<true, false>(p, y, y, n, dx, result);
}

template<real T, usize W>
[[nodiscard]] i32
cum_trapezoid(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, buffer<T> &out, usize n) noexcept
{
  return __samples::cumulative<false, true>(p, x, y, out, n, T{});
}

template<real T, usize W>
[[nodiscard]] i32
cum_trapezoid(plan<T, W> &p, const buffer<T> &y, buffer<T> &out, usize n, __value_t<T> dx) noexcept
{
  return __samples::cumulative<false, false>(p, y, y, out, n, dx);
}

template<real T, usize W>
[[nodiscard]] i32
cum_simpson(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, buffer<T> &out, usize n) noexcept
{
  return __samples::cumulative<true, true>(p, x, y, out, n, T{});
}

template<real T, usize W>
[[nodiscard]] i32
cum_simpson(plan<T, W> &p, const buffer<T> &y, buffer<T> &out, usize n, __value_t<T> dx) noexcept
{
  return __samples::cumulative<true, false>(p, y, y, out, n, dx);
}
}      // namespace micron::math::integrate::gpu
