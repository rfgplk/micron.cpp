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
kernel void mc_pack_chirp(global const C *src, global C *dst, global const C *phase, uint n, uint padded, uint inverse, uint mode, uint size) {
  uint i = get_global_id(0), k = i & (padded-1);
  if (i>=size) return;
  C z = (C)0;
  if (k<n) {
    z = read_value(src,(i/padded)*n+k,n,k,mode);
    if (inverse) z.y = -z.y;
    z = butterfly(z,phase[k],0);
  }
  dst[i] = z;
}
kernel void mc_multiply_chirp(global C *data, global const C *filter, uint padded, uint size) {
  uint i = get_global_id(0);
  if (i>=size) return;
  data[i] = butterfly(data[i],filter[i & (padded-1)],0);
}
kernel void mc_unwind_chirp(global const C *src, global C *dst, global const C *phase, uint n, uint padded,
                            uint count, uint inverse, uint mode, T scale) {
  uint i = get_global_id(0);
  if (i>=count) return;
  uint width = mode==1 ? n/2+1 : n, k = i%width;
  C z = butterfly(src[(i/width)*padded+k],phase[k],0)*scale;
  if (inverse) z.y = -z.y;
  if (mode==1 && (!k || 2*k==n)) z.y = 0;
  if (mode==2) ((global T *)dst)[i] = z.x;
  else dst[i] = z;
}
inline void write_value(global C *dst, C z, uint i, uint n, uint mode) {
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
kernel void mc_fft(global const C *src, global C *dst, global const C *roots, uint n, uint length, T scale, uint inverse, uint mode) {
  local C data[8*W];
  uint tile = min(n,(uint)(8*W)), span = max(tile,(uint)(2*W));
  uint base = get_group_id(0)*span, lane = get_local_id(0);
  uint row = (base & ~(n-1)) + reverse_bits(base & (n-1),n);
  for (uint j = lane; j < span; j += W) {
    uint i = row + j*(n/tile);
    uint k = (j & ~(tile-1)) + reverse_bits(j & (tile-1),tile);
    data[k] = i < length ? read_value(src,i,n,i & (n-1),mode) : (C)0;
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
    else write_value(dst,data[j]*scale,base+j,n,mode);
  }
}

kernel void mc_fft_quad(global C *data, global C *dst, global const C *roots, uint n, uint h, T scale, uint inverse, uint mode) {
  uint j = get_global_id(0), k = j & (h-1), i = 4*j-3*k;
  C a = data[i], b = data[i+h], c = data[i+2*h], d = data[i+3*h];
  radix4(&a,&b,&c,&d,roots,k*(n/(4*h)),inverse);
  if (4*h == n) {
    write_value(dst,a*scale,i,n,mode);
    write_value(dst,b*scale,i+h,n,mode);
    write_value(dst,c*scale,i+2*h,n,mode);
    write_value(dst,d*scale,i+3*h,n,mode);
  } else {
    data[i] = a;
    data[i+h] = b;
    data[i+2*h] = c;
    data[i+3*h] = d;
  }
}

kernel void mc_fft_step(global C *data, global C *dst, global const C *roots, uint n, uint h, T scale, uint inverse, uint mode) {
  uint j = get_global_id(0), k = j & (h-1), i = 2*j-k;
  C a = data[i], b = butterfly(data[i+h],roots[k*(n/(2*h))],inverse);
  write_value(dst,(a+b)*scale,i,n,mode);
  write_value(dst,(a-b)*scale,i+h,n,mode);
}
)";
}      // namespace __radix

// NOTE: reuse radix roots and the last bluestein convolution across batches
template<real T, usize W = 128> class workspace
{
  static_assert(sizeof(complex<T>) == 2 * sizeof(T));
  buffer<complex<T>> __roots, __phase, __filter, __data;
  usize __size{}, __chirp_size{};

  [[nodiscard]] static constexpr u32
  __padded(usize n) noexcept
  {
    if ( n > (max_count + 1) / 4 ) return 0;
    u32 padded = 1;
    while ( padded < 2 * n - 1 ) padded *= 2;
    return padded;
  }

  [[nodiscard]] i32
  __grow(buffer<complex<T>> &data, usize count) noexcept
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
    if ( i32 e = work.template launch<__radix::source>("mc_pack_chirp", size, in, __data.storage(), __phase.storage(), n, padded, inverse,
                                                       mode, size) )
      return e;
    if ( i32 e = execute<domain::complex>(__data, __data, padded, direction::forward, normalization::backward, batches) ) return e;
    if ( i32 e = work.template launch<__radix::source>("mc_multiply_chirp", size, __data.storage(), __filter.storage(), padded, size) )
      return e;
    if ( i32 e = execute<domain::complex>(__data, __data, padded, direction::backward, normalization::backward, batches) ) return e;
    return work.template launch<__radix::source>("mc_unwind_chirp", count, __data.storage(), out, __phase.storage(), n, padded, count,
                                                 inverse, mode, scale);
  }

public:
  plan<T, W> work;

  explicit workspace(cl::device &dev) noexcept : work(dev) { }

  [[nodiscard]] i32
  prepare(usize n) noexcept
  {
    if ( !n || n > max_count ) return cl::invalid_value;
    if ( i32 e = work.check(n) ) return e;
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
    if ( !batches ) return 0;
    const usize total = n * batches, packed = (n / 2 + 1) * batches;
    if ( i32 e = work.check(Mode == domain::real_backward ? packed : total, in) ) return e;
    if ( i32 e = work.check(Mode == domain::real_forward ? packed : total, out) ) return e;
    const u32 length = static_cast<u32>(n), inverse = dir == direction::backward;
    const T scale = __impl::__scale<T>(norm, dir, n);
    if ( n & (n - 1) )
      return __bluestein(in.storage(), out.storage(), length, static_cast<u32>(batches), inverse, static_cast<u32>(Mode), scale);
    if ( i32 e = prepare(n) ) return e;
    constexpr usize tile = 8 * W;
    if ( n > tile ) {
      if ( total > numeric_limits<usize>::max() / sizeof(complex<T>) ) return cl::invalid_buffer_size;
      if ( i32 e = work.reserve(total * sizeof(complex<T>)) ) return e;
    }
    const usize span = n > tile ? tile : n < 2 * W ? 2 * W : n;
    const auto &dest = n > tile ? work.scratch() : out.storage();
    if ( i32 e = work.template launch<__radix::source>("mc_fft", ((total + span - 1) / span) * W, in.storage(), dest, __roots.storage(),
                                                       length, static_cast<u32>(total), scale, inverse, static_cast<u32>(Mode)) )
      return e;
    for ( u32 h = tile; h < n; h *= 4 ) {
      const bool quad = h < n / 2;
      if ( i32 e = work.template launch<__radix::source>(quad ? "mc_fft_quad" : "mc_fft_step", total / (quad ? 4 : 2), dest, out.storage(),
                                                         __roots.storage(), length, h, scale, inverse, static_cast<u32>(Mode)) )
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
