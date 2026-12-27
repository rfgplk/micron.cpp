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
inline constexpr auto source = parallel::gpu::__kernel_text(parallel::gpu::__scan::__source, fixed_string(R"(
inline T trap(global const T *x, global const T *y, uint i, T dx, uint irregular) {
  T width = irregular ? x[i+1] - x[i] : dx;
  return ((T)0.5 * width) * (y[i] + y[i+1]);
}
inline T panel(global const T *x, global const T *y, uint i, T dx, uint irregular) {
  if (!irregular) return (dx / (T)3) * (y[i] + (T)4*y[i+1] + y[i+2]);
  T a = x[i+1]-x[i], b = x[i+2]-x[i+1], h = a+b;
  if (!a || !b) return 0;
  return (h/(T)6) * (((T)2-b/a)*y[i] + (h*h/(a*b))*y[i+1] + ((T)2-a/b)*y[i+2]);
}
inline void reduce(local T *s, T v, global T *out) {
  uint t = get_local_id(0);
  s[t] = v;
  for (uint d = W/2; d; d >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (t < d) s[t] += s[t+d];
  }
  if (!t) out[get_group_id(0)] = s[0];
}
kernel void mc_integrate(global const T *x, global const T *y, global T *out, uint n, T dx, uint irregular, uint simpson) {
  local T s[W];
  T sum = 0;
  uint step = 1 + simpson;
  for (uint i = get_global_id(0)*step; i < n-1; i += get_global_size(0)*step)
    sum += simpson && i+2 < n ? panel(x,y,i,dx,irregular) : trap(x,y,i,dx,irregular);
  reduce(s, sum, out);
}
kernel void mc_integrate_finish(global const T *src, global T *out, uint n) {
  local T s[W];
  T sum = 0;
  for (uint i = get_local_id(0); i < n; i += W) sum += src[i];
  reduce(s, sum, out);
}
// NOTE: odd simpson prefixes include the trailing trapezoid only once
kernel void mc_areas(global const T *x, global const T *y, global T *a, global T *totals, uint n, T dx, uint irregular, uint simpson) {
  uint lane = get_local_id(0), g = get_group_id(0);
  local T banks[2*W], previous;
  T seed = 0;
  for (uint base = 4*W*g; base<n; base += 4*W) {
    uint i = base+4*lane;
    T t0 = i+1<n ? trap(x,y,i,dx,irregular) : 0;
    T t2 = i+3<n ? trap(x,y,i+2,dx,irregular) : 0;
    T p0 = i+2<n ? (simpson ? panel(x,y,i,dx,irregular) : t0+trap(x,y,i+1,dx,irregular)) : 0;
    T p2 = i+4<n ? (simpson ? panel(x,y,i+2,dx,irregular) : t2+trap(x,y,i+3,dx,irregular)) : 0;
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
  T v = g ? totals[g-1] : 0;
  if (i+4<=n) vstore4(vload4(0,a+i)+v,0,out+i);
  else for(uint k=0;k<4;++k) if(i+k<n) out[i+k] = a[i+k]+v;
}
)"));

template<bool Simpson, bool Irregular, real T, usize W>
[[nodiscard]] i32
total(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, usize n, T dx, T &out) noexcept
{
  if ( i32 e = p.check(n, x, y) ) return e;
  if ( n < 2 ) {
    out = T{};
    return 0;
  }
  const usize count = Simpson ? n / 2 : n - 1;
  const usize blocks = (count + 4 * W - 1) / (4 * W);
  const u32 groups = count <= 32 * W ? 1 : static_cast<u32>(blocks > 1024 ? 1024 : blocks);
  if ( i32 e = p.reserve(groups * sizeof(T), sizeof(T)) ) return e;
  if ( i32 e = p.template launch<source>("mc_integrate", groups * W, x.storage(), y.storage(), p.scratch(groups == 1), static_cast<u32>(n),
                                         dx, u32(Irregular), u32(Simpson)) )
    return e;
  if ( groups > 1 )
    if ( i32 e = p.template launch<source>("mc_integrate_finish", W, p.scratch(), p.scratch(true), groups) ) return e;
  return p.device().read(p.scratch(true), &out, sizeof(T));
}

template<bool Simpson, bool Irregular, real T, usize W>
[[nodiscard]] i32
cumulative(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, buffer<T> &out, usize n, T dx) noexcept
{
  namespace scan = parallel::gpu::__scan;
  if ( !n ) return 0;
  if ( i32 e = p.check(n, x, y, out) ) return e;
  if ( n == 1 ) return p.device().fill(out.storage(), T{}, sizeof(T));
  const auto length = static_cast<u32>(n);
  const u32 groups = scan::__groups<W>(length), count = groups - 1;
  const usize space = count + scan::__space<W>(count);
  if ( i32 e = p.reserve(count ? n * sizeof(T) : 0, space * sizeof(T)) ) return e;
  const auto &areas = count ? p.scratch() : out.storage();
  const auto &totals = count ? p.scratch(true) : out.storage();
  if ( i32 e = p.template launch<source>("mc_areas", groups * W, x.storage(), y.storage(), areas, totals, length, dx, u32(Irregular),
                                         u32(Simpson)) )
    return e;
  if ( !count ) return 0;
  if ( count > 1 )
    if ( i32 e = scan::__level<false>(p, totals, totals, totals, count, 0, count, T{}, scan::__mode::inclusive) ) return e;
  return p.template launch<source>("mc_accumulate", groups * W, areas, totals, out.storage(), length);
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
