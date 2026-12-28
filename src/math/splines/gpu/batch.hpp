//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../compute/device.hpp"
#include "../bspline.hpp"
#include "../cubic_1d.hpp"
#include "../linear_1d.hpp"
#include "../nearest_1d.hpp"

namespace micron::math::splines::gpu
{
using compute::gpu::buffer;
using compute::gpu::max_count;
using compute::gpu::plan;
using compute::gpu::real;

namespace __batch
{
inline constexpr char source[] = R"(
inline T fraction(T x, T lo, T hi) {
  T den=hi-lo;
  if (isfinite(den)) return (x-lo)/den;
  return (x*(T)0.5f-lo*(T)0.5f)/(hi*(T)0.5f-lo*(T)0.5f);
}
inline T difference(T x, T y, int *exponent) {
  T delta=x-y;
  if (isfinite(delta)) return frexp(delta,exponent);
  T m=frexp(x*(T)0.5f-y*(T)0.5f,exponent);
  ++*exponent;
  return m;
}
inline T blend(T x, T lo, T hi, T a, T b) {
  if (x==lo || hi<=lo) return a;
  if (x==hi) return b;
  if (a==b) return a;
  // NOTE: measure from the nearer endpoint to retain small displacements.
  if (fabs(x-hi)<fabs(x-lo)) {
    T tmp=lo; lo=hi; hi=tmp;
    tmp=a; a=b; b=tmp;
  }
  T t=fraction(x,lo,hi);
  // NOTE: the ratio may overflow or underflow while the product is finite.
  if (!isnormal(t) && isfinite(x) && isfinite(a) && isfinite(b)) {
    int ex,ey,ew;
    T dx=difference(x,lo,&ex), dy=difference(b,a,&ey), width=difference(hi,lo,&ew);
    int e=ex+ey-ew;
    if (e>0) return ldexp(fma(dx/width,dy,ldexp(a,-e)),e);
    return a+ldexp((dx/width)*dy,e);
  }
  if (signbit(a)!=signbit(b)) return fma(t,b,((T)1-t)*a);
  return fma(t,b-a,a);
}
inline uint segment(global const T *xs, T x, uint lo, uint hi) {
  // NOTE: validate the interpolated interval before falling back on irregular grids
  T ratio = fraction(x,xs[lo],xs[hi]);
  uint j = lo + min(hi-lo-1, convert_uint_sat_rtz(ratio*(T)(hi-lo)));
  if (xs[j]<=x && x<xs[j+1]) return j;
  while (hi-lo>1) {
    uint mid = lo + ((hi-lo)>>1);
    if (xs[mid] <= x) lo = mid;
    else hi = mid;
  }
  return lo;
}

kernel void mc_interpolate(global const T *xs, global const T *ys, global const T *q, global T *out,
                           uint n, uint count, uint mode, uint linear) {
  uint i = get_global_id(0);
  if (i>=count) return;
  T x = q[i];
  if (x<=xs[0] || x>=xs[n-1]) {
    uint j = x<=xs[0] ? 0 : n-1, k = j ? n-2 : 0;
    out[i] = mode==2 ? (T)0 : linear && mode==1 ? blend(x,xs[k],xs[k+1],ys[k],ys[k+1]) : ys[j];
    return;
  }
  uint j = segment(xs,x,0,n-1);
  T t = x-xs[j], y = ys[j], z = ys[j+1];
  out[i] = linear ? blend(x,xs[j],xs[j+1],y,z) : t<xs[j+1]-x ? y : z;
}

kernel void mc_cubic(global const T *xs, global const T4 *coeffs, global const T *q, global T *out,
                     uint n, uint count, uint mode, uint order) {
  uint i = get_global_id(0);
  if (i>=count) return;
  T x = q[i], left = xs[0], right = xs[n-1];
  if ((!order && mode==2 && (x<=left || x>=right)) ||
      (order && (mode!=1 || order!=1) && (x<left || x>right))) {
    out[i] = 0;
    return;
  }
  uint j = segment(xs,x,0,n-1);
  T z = x<left ? left : x>right ? right : x, t = z-xs[j];
  T4 v = coeffs[j];
  // NOTE: apply the displacement before multiplying large cubic coefficients
  T slope = t==0 ? v.y : fma(fma((T)3,v.w*t,2*v.z),t,v.y);
  if (t!=0 && !isfinite(slope)) slope = fma((T)3,(v.w*t)*t,fma((T)2,v.z*t,v.y));
  if (order==0) {
    T value = fma(fma(fma(v.w,t,v.z),t,v.y),t,v.x);
    out[i] = mode==1 && x!=z ? fma(slope,x-z,value) : value;
  } else if (order==1) out[i] = slope;
  else if (order==2) out[i] = 2*fma((T)3,v.w*t,v.z);
  else out[i] = order==3 ? 6*v.w : 0;
}

kernel void mc_deboor(global const T *u, global const T *ctrl, global const T *q, global T *out,
                      uint n, uint count, uint degree) {
  uint i = get_global_id(0);
  if (i>=count) return;
  T x = q[i];
  x = x<u[degree] ? u[degree] : x>u[n] ? u[n] : x;
  uint k = x>=u[n] ? n-1 : x<=u[degree] ? degree : segment(u,x,degree,n);
  // NOTE: keep the common cubic recurrence entirely in registers
  if (degree==3) {
    T4 v = vload4(0,ctrl+k-3);
    T a = blend(x,u[k-2],u[k+1],v.x,v.y);
    T b = blend(x,u[k-1],u[k+2],v.y,v.z);
    T c = blend(x,u[k],u[k+3],v.z,v.w);
    T d = blend(x,u[k-1],u[k+1],a,b);
    T e = blend(x,u[k],u[k+2],b,c);
    out[i] = blend(x,u[k],u[k+1],d,e);
    return;
  }
  T d[17];
  for (uint j=0; j<=degree; ++j) d[j] = ctrl[k-degree+j];
  for (uint r=1; r<=degree; ++r) {
    for (uint j=degree; j>=r; --j) {
      d[j] = blend(x,u[k+j-degree],u[k+1+j-r],d[j-1],d[j]);
    }
  }
  out[i] = d[degree];
}
)";
enum class kind { nearest, linear, cubic, basis };
}      // namespace __batch

// NOTE: upload takes a snapshot independent of the mutable interval cursor
template<real T> class spline
{
  using kind = __batch::kind;
  cl::buffer __knots, __coeffs;
  cl::api::cl_context __ctx{};
  u32 __n{}, __mode{};
  kind __kind{};

  template<usize W, class U>
  [[nodiscard]] i32
  __upload(plan<T, W> &p, kind type, const vector<T> &knots, const vector<U> &values, u32 mode) noexcept
  {
    const usize n = knots.size(), m = values.size();
    if ( i32 e = p.check(n) ) return e;
    if ( type == kind::basis ) {
      if ( !mode || mode > bspline_max_degree || m <= mode || m > max_count || n != m + mode + 1 ) return cl::invalid_value;
    } else if ( n < 2 || m != n - (type == kind::cubic) || mode > static_cast<u32>(extrap::error_value) )
      return cl::invalid_value;
    for ( usize i = 0; i < n; ++i ) {
      if ( !__builtin_isfinite(knots[i]) ) return cl::invalid_value;
      if ( i && (type == kind::basis ? knots[i] < knots[i - 1] : knots[i] <= knots[i - 1]) ) return cl::invalid_value;
    }
    __n = 0;
    auto &dev = p.device();
    if ( __ctx != dev.native_context() ) {
      __knots.reset();
      __coeffs.reset();
      __ctx = dev.native_context();
    }
    auto grow = [&](cl::buffer &v, usize bytes) -> i32 {
      if ( v.size() >= bytes ) return 0;
      v.reset();
      return dev.allocate(v, bytes, cl::buffer_access::read_only);
    };
    if ( i32 e = grow(__knots, n * sizeof(T)) ) return e;
    if ( i32 e = grow(__coeffs, m * sizeof(U)) ) return e;
    cl::event done;
    if ( i32 e = dev.write_async(done, __knots, knots.data(), n * sizeof(T)) ) return e;
    const i32 copy = dev.write(__coeffs, values.data(), m * sizeof(U));
    const i32 status = done.wait();
    if ( copy || status ) return copy ? copy : status;
    __n = static_cast<u32>(type == kind::basis ? m : n);
    __mode = mode;
    __kind = type;
    return 0;
  }

public:
  template<usize W>
  [[nodiscard]] i32
  upload(plan<T, W> &p, const nearest_1d<T> &s) noexcept
  {
    return __upload(p, kind::nearest, s.xs, s.ys, static_cast<u32>(s.mode));
  }

  template<usize W>
  [[nodiscard]] i32
  upload(plan<T, W> &p, const linear_1d<T> &s) noexcept
  {
    return __upload(p, kind::linear, s.xs, s.ys, static_cast<u32>(s.mode));
  }

  template<usize W>
  [[nodiscard]] i32
  upload(plan<T, W> &p, const cubic_spline_1d<T> &s) noexcept
  {
    static_assert(sizeof(poly_coeffs<T, 3>) == 4 * sizeof(T));
    return __upload(p, kind::cubic, s.xs, s.seg, static_cast<u32>(s.mode));
  }

  template<usize W>
  [[nodiscard]] i32
  upload(plan<T, W> &p, const bspline<T> &s) noexcept
  {
    static_assert(bspline_max_degree == 16);
    return __upload(p, kind::basis, s.knots, s.ctrl, s.degree);
  }

  template<usize W>
  [[nodiscard]] i32
  execute(plan<T, W> &p, const buffer<T> &x, buffer<T> &out, usize n, u32 order = 0) const noexcept
  {
    if ( !n ) return 0;
    if ( !__n || (order && __kind != kind::cubic) ) return cl::invalid_operation;
    if ( i32 e = p.read(n, x) ) return e;
    if ( i32 e = p.write(n, out) ) return e;
    const auto count = static_cast<u32>(n);
    if ( __kind == kind::basis )
      return p.template launch<__batch::source>("mc_deboor", n, __knots, __coeffs, x.storage(), out.storage(), __n, count, __mode);
    return p.template launch<__batch::source>(__kind == kind::cubic ? "mc_cubic" : "mc_interpolate", n, __knots, __coeffs, x.storage(),
                                              out.storage(), __n, count, __mode,
                                              __kind == kind::cubic ? order : u32(__kind == kind::linear));
  }
};

template<real T, usize W>
[[nodiscard]] i32
evaluate(plan<T, W> &p, const spline<T> &s, const buffer<T> &x, buffer<T> &out, usize n) noexcept
{
  return s.execute(p, x, out, n);
}

template<real T, usize W>
[[nodiscard]] i32
derivative(plan<T, W> &p, const spline<T> &s, const buffer<T> &x, buffer<T> &out, usize n, u32 order = 1) noexcept
{
  return s.execute(p, x, out, n, order);
}
}      // namespace micron::math::splines::gpu
