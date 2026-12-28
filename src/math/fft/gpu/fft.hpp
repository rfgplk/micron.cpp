//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../compute/device.hpp"
#include "../common.hpp"

namespace micron::math::fft::gpu
{
using compute::gpu::buffer;
using compute::gpu::max_count;
using compute::gpu::plan;
using compute::gpu::real;

namespace __radix
{
inline constexpr char source[] = R"(
#if MC_BITS == 64
typedef double2 C;
#define TAU ((T)6.2831853071795864769)
#else
typedef float2 C;
#define TAU ((T)6.2831853071795864769f)
#endif

kernel void mc_roots(global C *roots, uint n) {
  uint i = get_global_id(0);
  if (i >= max(1u,n/2)) return;
  if (!i) roots[0] = (C)(1,0);
  else if (i == n/4) roots[i] = (C)(0,-1);
  else {
    T co;
    T si = sincos(-TAU * ((T)i / (T)n), &co);
    roots[i] = (C)(co,si);
  }
}

inline C butterfly(C z, C root, uint inverse) {
  if (inverse) root.y = -root.y;
  return fma(z,(C)root.x,(C)(-z.y,z.x)*root.y);
}
inline uint reverse_bits(uint i, uint n) {
  i = ((i & 0x55555555u) << 1) | ((i >> 1) & 0x55555555u);
  i = ((i & 0x33333333u) << 2) | ((i >> 2) & 0x33333333u);
  i = ((i & 0x0f0f0f0fu) << 4) | ((i >> 4) & 0x0f0f0f0fu);
  i = ((i & 0x00ff00ffu) << 8) | ((i >> 8) & 0x00ff00ffu);
  return n == 1 ? 0 : rotate(i,16u) >> (clz(n)+1);
}
inline C read_value(global const C *src, uint i, uint n, uint k, uint mode) {
  if (mode == 1) return (C)(((global const T *)src)[i],0);
  if (mode != 2) return src[i];
  uint offset = (i/n)*(n/2+1);
  C z = src[offset + min(k,n-k)];
  if (!k || 2*k == n) z.y = 0;
  if (k > n/2) z.y = -z.y;
  return z;
}
// NOTE: reduce the squared index before converting to floating point
kernel void mc_chirp(global C *phase, global C *filter, uint n, uint padded) {
  uint i = get_global_id(0);
  if (i>=padded) return;
  uint k = min(i,padded-i);
  if (k>=n) {
    filter[i] = (C)0;
    return;
  }
  uint t = ((ulong)k*k) % (2*n);
  T co, si = sincos(-TAU*((T)t/(T)(2*n)), &co);
  if (i<n) phase[i] = (C)(co,si);
  filter[i] = (C)(co,-si);
}
// NOTE: one exponent per transform keeps normalization exact for tiny inputs
inline int mc_power(T peak) {
  return peak==0 ? -4096 : isfinite(peak) ? ilogb(peak) : 0;
}
inline T mc_peak(T peak, C v) {
  return fmax(peak,fmax(fabs(v.x),fabs(v.y)));
}
kernel void mc_short_powers(global const C *src, global int *powers, uint n, uint mode, uint batches) {
  uint r=get_global_id(0);
  if (r>=batches) return;
  T peak=0;
  for (uint k=0; k<n; ++k) peak=mc_peak(peak,read_value(src,r*n+k,n,k,mode));
  powers[r]=mc_power(peak);
}
kernel void mc_powers(global const C *src, global int *powers, uint n, uint mode, uint tiles) {
  uint g=get_group_id(0), r=g/tiles, t=get_local_id(0);
  uint start=(g%tiles)*(64*W), end=min(n,start+64*W);
  local T peaks[W];
  T peak=0;
  for (uint base=start; base<end; base+=W) {
    uint k=base+t;
    if (k<end) peak=mc_peak(peak,read_value(src,r*n+k,n,k,mode));
  }
  peaks[t]=peak;
  for (uint d=W/2; d; d>>=1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (t<d) peaks[t]=fmax(peaks[t],peaks[t+d]);
  }
  if (!t) {
    int power=mc_power(peaks[0]);
    if (tiles==1) powers[r]=power;
    else atomic_max(powers+r,power);
  }
}
kernel void mc_pack_chirp(global const C *src, global C *dst, global const C *phase, global const int *powers,
                          uint n, uint padded, uint inverse, uint mode, uint count) {
  uint i=get_global_id(0), r=i/padded, k=i%padded;
  if (i>=count) return;
  C z=(C)0;
  if (k<n) {
    z=read_value(src,r*n+k,n,k,mode);
    int power=powers[r];
    if (power && power!=-4096) z=ldexp(z,-power);
    if (inverse) z.y=-z.y;
    z=butterfly(z,phase[k],0);
  }
  dst[i]=z;
}
kernel void mc_multiply_chirp(global C *data, global const C *filter, uint padded, uint size) {
  uint i = get_global_id(0);
  if (i>=size) return;
  data[i] = butterfly(data[i],filter[i & (padded-1)],0);
}
kernel void mc_unwind_chirp(global const C *src, global C *dst, global const C *phase, global const int *powers, uint n, uint padded,
                            uint count, uint inverse, uint mode, T scale) {
  uint i = get_global_id(0);
  if (i>=count) return;
  uint width = mode==1 ? n/2+1 : n, k = i%width;
  int power=powers[i/width];
  power=(power==-4096 ? 0 : power)-(31-(int)clz(padded));
  C z=butterfly(src[(i/width)*padded+k],phase[k],0)*scale;
  if (power) z=ldexp(z,power);
  if (inverse) z.y = -z.y;
  if (mode==1 && (!k || 2*k==n)) z.y = 0;
  if (mode==2) ((global T *)dst)[i] = z.x;
  else dst[i] = z;
}
inline int mc_exponent(global const int *powers, uint r, T scale) {
  if (scale==1) return 0;
  int power=powers[r];
  return power>(MC_BITS==32 ? 93 : 989) ? power : 0;
}
inline void write_value(global C *dst, C z, uint i, uint n, uint mode, global const int *powers, T scale) {
  int power=mc_exponent(powers,i/n,scale);
  z*=scale;
  if (power) z=ldexp(z,power);
  if (mode == 1) {
    uint k = i & (n-1);
    if (!k || 2*k == n) z.y = 0;
    if (k <= n/2) dst[(i/n)*(n/2+1)+k] = z;
  } else if (mode == 2) ((global T *)dst)[i] = z.x;
  else dst[i] = z;
}

inline void radix4(C *a, C *b, C *c, C *d, global const C *roots, uint k, uint inverse) {
  C w = roots[k], w2 = roots[2*k];
  C b0 = butterfly(*b,w2,inverse), d0 = butterfly(*d,w2,inverse);
  C x = *a+b0, y = *a-b0;
  C u = butterfly(*c+d0,w,inverse), v = butterfly(*c-d0,(C)(w.y,-w.x),inverse);
  *a = x+u;
  *b = y+v;
  *c = x-u;
  *d = y-v;
}

// NOTE: pack short transforms into one group and process longer transforms in tiles
kernel void mc_fft(global const C *src, global C *dst, global const C *roots, uint n, uint length, T scale, uint inverse,
                   uint mode, global const int *powers) {
  local C data[8*W];
  uint tile = min(n,(uint)(8*W)), span = max(tile,(uint)(2*W));
  uint base = get_group_id(0)*span, lane = get_local_id(0);
  uint row = (base & ~(n-1)) + reverse_bits(base & (n-1),n);
  for (uint j = lane; j < span; j += W) {
    uint i = row + j*(n/tile);
    uint k = (j & ~(tile-1)) + reverse_bits(j & (tile-1),tile);
    C z=(C)0;
    if (i<length) {
      z=read_value(src,i,n,i & (n-1),mode);
      int power=mc_exponent(powers,i/n,scale);
      if (power) z=ldexp(z,-power);
    }
    data[k]=z;
  }
  barrier(CLK_LOCAL_MEM_FENCE | CLK_GLOBAL_MEM_FENCE);
  // NOTE: fuse adjacent stages when every lane can own four values
  uint h = 1;
  if (span >= 4*W) {
    for (; h < tile/2; h <<= 2) {
      for (uint j = lane; j < span/4; j += W) {
        uint k = j & (h-1), i = 4*j-3*k;
        C a = data[i], b = data[i+h], c = data[i+2*h], d = data[i+3*h];
        radix4(&a,&b,&c,&d,roots,k*(n/(4*h)),inverse);
        data[i] = a;
        data[i+h] = b;
        data[i+2*h] = c;
        data[i+3*h] = d;
      }
      barrier(CLK_LOCAL_MEM_FENCE);
    }
  }
  for (; h < tile; h <<= 1) {
    for (uint j = lane; j < span/2; j += W) {
      uint k = j & (h-1), i = 2*j-k;
      C a = data[i], b = butterfly(data[i+h],roots[k*(n/(2*h))],inverse);
      data[i] = a+b;
      data[i+h] = a-b;
    }
    barrier(CLK_LOCAL_MEM_FENCE);
  }
  for (uint j = lane; j < span && base+j < length; j += W) {
    if (n > tile) dst[base+j] = data[j];
    else write_value(dst,data[j],base+j,n,mode,powers,scale);
  }
}

kernel void mc_fft_quad(global C *data, global C *dst, global const C *roots, uint n, uint h, uint inverse, uint mode,
                        global const int *powers, T scale) {
  uint j = get_global_id(0), k = j & (h-1), i = 4*j-3*k;
  C a = data[i], b = data[i+h], c = data[i+2*h], d = data[i+3*h];
  radix4(&a,&b,&c,&d,roots,k*(n/(4*h)),inverse);
  if (4*h == n) {
    write_value(dst,a,i,n,mode,powers,scale);
    write_value(dst,b,i+h,n,mode,powers,scale);
    write_value(dst,c,i+2*h,n,mode,powers,scale);
    write_value(dst,d,i+3*h,n,mode,powers,scale);
  } else {
    data[i] = a;
    data[i+h] = b;
    data[i+2*h] = c;
    data[i+3*h] = d;
  }
}

kernel void mc_fft_step(global C *data, global C *dst, global const C *roots, uint n, uint h, uint inverse, uint mode,
                        global const int *powers, T scale) {
  uint j = get_global_id(0), k = j & (h-1), i = 2*j-k;
  C a = data[i], b = butterfly(data[i+h],roots[k*(n/(2*h))],inverse);
  write_value(dst,(a+b),i,n,mode,powers,scale);
  write_value(dst,(a-b),i+h,n,mode,powers,scale);
}
)";

template<real T, usize W>
[[nodiscard]] i32
powers(plan<T, W> &p, const cl::buffer &in, const cl::buffer &out, u32 n, u32 mode, usize batches) noexcept
{
  if ( n < W ) return p.template launch<source>("mc_short_powers", batches, in, out, n, mode, u32(batches));
  const usize tiles = (n + 64 * W - 1) / (64 * W);
  if ( tiles > 1 )
    if ( i32 e = p.device().fill(out, i32(-4096), batches * sizeof(i32)) ) return e;
  return p.template launch<source>("mc_powers", tiles * batches * W, in, out, n, mode, u32(tiles));
}
}      // namespace __radix

// NOTE: reuse radix roots and the last bluestein convolution across batches
template<real T, usize W = 128> class workspace
{
  static_assert(sizeof(complex<T>) == 2 * sizeof(T));
  buffer<complex<T>> __roots, __phase, __filter, __data;
  buffer<i32> __powers;
  cl::api::cl_context __ctx{};
  usize __size{}, __chirp_size{};

  [[nodiscard]] static constexpr u32
  __padded(usize n) noexcept
  {
    if ( n > (max_count + 1) / 4 ) return 0;
    u32 padded = 1;
    while ( padded < 2 * n - 1 ) padded *= 2;
    return padded;
  }

  template<class U>
  [[nodiscard]] i32
  __grow(buffer<U> &data, usize count) noexcept
  {
    if ( data.size() >= count ) return 0;
    data.reset();
    return data.allocate(work.device(), count);
  }

  [[nodiscard]] i32
  __prepare_chirp(usize n) noexcept
  {
    const u32 padded = __padded(n);
    if ( !padded ) return cl::invalid_value;
    if ( __chirp_size == n ) return 0;
    __chirp_size = 0;
    if ( i32 e = __grow(__phase, n) ) return e;
    if ( i32 e = __grow(__filter, padded) ) return e;
    if ( i32 e
         = work.template launch<__radix::source>("mc_chirp", padded, __phase.storage(), __filter.storage(), static_cast<u32>(n), padded) )
      return e;
    if ( i32 e = execute<domain::complex>(__filter, __filter, padded, direction::forward, normalization::backward, 1) ) return e;
    __chirp_size = n;
    return 0;
  }

  [[nodiscard]] i32
  __bluestein(const cl::buffer &in, const cl::buffer &out, u32 n, u32 batches, u32 inverse, u32 mode, T scale) noexcept
  {
    const u32 padded = __padded(n);
    if ( !padded || batches > max_count / padded ) return cl::invalid_value;
    if ( i32 e = __prepare_chirp(n) ) return e;
    const u32 size = padded * batches, count = (mode == static_cast<u32>(domain::real_forward) ? n / 2 + 1 : n) * batches;
    if ( i32 e = __grow(__data, size) ) return e;
    if ( i32 e = __grow(__powers, batches) ) return e;
    if ( i32 e = __radix::powers(work, in, __powers.storage(), n, mode, batches) ) return e;
    if ( i32 e = work.template launch<__radix::source>("mc_pack_chirp", size, in, __data.storage(), __phase.storage(), __powers.storage(),
                                                       n, padded, inverse, mode, size) )
      return e;
    if ( i32 e = execute<domain::complex>(__data, __data, padded, direction::forward, normalization::backward, batches) ) return e;
    if ( i32 e = work.template launch<__radix::source>("mc_multiply_chirp", size, __data.storage(), __filter.storage(), padded, size) )
      return e;
    // NOTE: the scaled chirp and input bound the raw inverse by four times padded cubed
    if ( i32 e = execute<domain::complex>(__data, __data, padded, direction::backward, normalization::forward, batches) ) return e;
    return work.template launch<__radix::source>("mc_unwind_chirp", count, __data.storage(), out, __phase.storage(), __powers.storage(), n,
                                                 padded, count, inverse, mode, scale);
  }

public:
  plan<T, W> work;

  explicit workspace(cl::device &dev) noexcept : __ctx(dev.native_context()), work(dev) { }

  void
  reset() noexcept
  {
    __roots.reset();
    __phase.reset();
    __filter.reset();
    __data.reset();
    __powers.reset();
    __size = __chirp_size = 0;
    work.reset();
    __ctx = work.device().native_context();
  }

  [[nodiscard]] i32
  prepare(usize n) noexcept
  {
    if ( !n || n > max_count ) return cl::invalid_value;
    if ( i32 e = work.check(n) ) return e;
    if ( __ctx != work.device().native_context() ) reset();
    if ( n & (n - 1) ) return __prepare_chirp(n);
    if ( __size == n ) return 0;
    __size = 0;
    const usize count = n > 1 ? n / 2 : 1;
    if ( i32 e = __grow(__roots, count) ) return e;
    if ( i32 e = work.template launch<__radix::source>("mc_roots", count, __roots.storage(), static_cast<u32>(n)) ) return e;
    __size = n;
    return 0;
  }

  template<domain Mode>
  [[nodiscard]] i32
  execute(const buffer<micron::conditional_t<Mode == domain::real_forward, T, complex<T>>> &in,
          buffer<micron::conditional_t<Mode == domain::real_backward, T, complex<T>>> &out, usize n, direction dir, normalization norm,
          usize batches) noexcept
  {
    if ( !n || n > max_count || batches > max_count / n || unsigned(dir) > unsigned(direction::backward)
         || unsigned(norm) > unsigned(normalization::ortho) )
      return cl::invalid_value;
    if constexpr ( Mode != domain::complex && Mode != domain::real_forward && Mode != domain::real_backward ) return cl::invalid_value;
    if ( (Mode == domain::real_forward && dir != direction::forward) || (Mode == domain::real_backward && dir != direction::backward) )
      return cl::invalid_value;
    if ( !batches ) return 0;
    const usize total = n * batches, packed = (n / 2 + 1) * batches;
    if ( i32 e = work.read(Mode == domain::real_backward ? packed : total, in) ) return e;
    if ( i32 e = work.write(Mode == domain::real_forward ? packed : total, out) ) return e;
    if ( __ctx != work.device().native_context() ) reset();
    const u32 length = static_cast<u32>(n), inverse = dir == direction::backward;
    const T scale = __impl::__scale<T>(norm, dir, n);
    if ( n & (n - 1) )
      return __bluestein(in.storage(), out.storage(), length, static_cast<u32>(batches), inverse, static_cast<u32>(Mode), scale);
    if ( i32 e = prepare(n) ) return e;
    constexpr usize tile = 8 * W;
    if ( n > tile && total > numeric_limits<usize>::max() / sizeof(complex<T>) ) return cl::invalid_buffer_size;
    if ( n > tile || scale != 1 ) {
      if ( i32 e = work.reserve(n > tile ? total * sizeof(complex<T>) : 0, scale != 1 ? batches * sizeof(i32) : 0) ) return e;
    }
    const auto &powers = scale != 1 ? work.scratch(true) : __roots.storage();
    if ( scale != 1 )
      if ( i32 e = __radix::powers(work, in.storage(), powers, length, static_cast<u32>(Mode), batches) ) return e;
    const usize span = n > tile ? tile : n < 2 * W ? 2 * W : n;
    const auto &dest = n > tile ? work.scratch() : out.storage();
    if ( i32 e = work.template launch<__radix::source>("mc_fft", ((total + span - 1) / span) * W, in.storage(), dest, __roots.storage(),
                                                       length, static_cast<u32>(total), scale, inverse, static_cast<u32>(Mode), powers) )
      return e;
    for ( u32 h = tile; h < n; h *= 4 ) {
      const bool quad = h < n / 2;
      if ( i32 e = work.template launch<__radix::source>(quad ? "mc_fft_quad" : "mc_fft_step", total / (quad ? 4 : 2), dest, out.storage(),
                                                         __roots.storage(), length, h, inverse, static_cast<u32>(Mode), powers, scale) )
        return e;
    }
    return 0;
  }
};

template<real T, usize W>
[[nodiscard]] i32
transform(workspace<T, W> &ws, const buffer<complex<T>> &in, buffer<complex<T>> &out, usize n, direction dir = direction::forward,
          normalization norm = normalization::backward, usize batches = 1) noexcept
{
  return ws.template execute<domain::complex>(in, out, n, dir, norm, batches);
}

template<real T, usize W>
[[nodiscard]] i32
ifft(workspace<T, W> &ws, const buffer<complex<T>> &in, buffer<complex<T>> &out, usize n, normalization norm = normalization::backward,
     usize batches = 1) noexcept
{
  return transform(ws, in, out, n, direction::backward, norm, batches);
}

template<real T, usize W>
[[nodiscard]] i32
rfft(workspace<T, W> &ws, const buffer<T> &in, buffer<complex<T>> &out, usize n, normalization norm = normalization::backward,
     usize batches = 1) noexcept
{
  return ws.template execute<domain::real_forward>(in, out, n, direction::forward, norm, batches);
}

template<real T, usize W>
[[nodiscard]] i32
irfft(workspace<T, W> &ws, const buffer<complex<T>> &in, buffer<T> &out, usize n, normalization norm = normalization::backward,
      usize batches = 1) noexcept
{
  return ws.template execute<domain::real_backward>(in, out, n, direction::backward, norm, batches);
}
}      // namespace micron::math::fft::gpu
