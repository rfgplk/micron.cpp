//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../convolution.hpp"
#include "fft.hpp"

namespace micron::math::fft::gpu
{
namespace __convolve
{
inline constexpr char source[] = R"(
kernel void mc_pad(global const T *src, global T *dst, uint length, uint padded, uint count, uint reverse, uint circular) {
  uint i = get_global_id(0);
  if (i >= count) return;
  uint j = i % padded;
  if (reverse && circular && j) j = padded-j;
  if (reverse && !circular && j<length) j = length-1-j;
  dst[i] = j<length ? src[(i/padded)*length+j] : 0;
}
kernel void mc_crop(global const T *src, global T *dst, uint length, uint padded, uint count, uint crop) {
  uint i = get_global_id(0);
  if (i<count) dst[i] = src[(i/length)*padded + i%length + crop];
}
kernel void mc_product(global T *signal, global const T *filter, uint count, uint bins) {
  uint i = get_global_id(0);
  if (i>=count) return;
  uint j = i % bins;
  T a = signal[2*i], b = signal[2*i+1], c = filter[2*j], d = filter[2*j+1];
  signal[2*i] = fma(a,c,-b*d);
  signal[2*i+1] = fma(a,d,b*c);
}
kernel void mc_direct(global const T *src, global const T *filter, global T *dst, uint n, uint m, uint len,
                      uint count, uint crop, uint reverse, uint circular) {
  uint i = get_global_id(0);
  if (i>=count) return;
  uint k = i%len+crop;
  src += (i/len)*n;
  T sum = 0;
  if (circular) {
    for (uint j = 0; j<m; ++j) {
      uint t = reverse ? k+j : k+len-j;
      if (t >= len) t -= len;
      if (t<n) sum = fma(src[t],filter[j],sum);
    }
  } else {
    uint end = min(m,k+1);
    for (uint j = sub_sat(k+1,n); j<end; ++j)
      sum = fma(src[k-j],filter[reverse ? m-1-j : j],sum);
  }
  dst[i] = sum;
}
)";
}      // namespace __convolve

// NOTE: a fixed real kernel shared by every row in the batch
template<real T, usize W = 128> class convolution_plan
{
  workspace<T, W> __ws;
  buffer<T> __time, __filter;
  buffer<complex<T>> __spectrum, __coefficients;
  u32 __n{}, __m{}, __len{}, __padded{}, __crop{}, __reverse{}, __circular{};
  bool __direct{}, __ready{};

  template<class U>
  [[nodiscard]] i32
  __grow(buffer<U> &v, usize n) noexcept
  {
    if ( v.size() >= n ) return 0;
    v.reset();
    return v.allocate(__ws.work.device(), n);
  }

public:
  explicit convolution_plan(cl::device &dev) noexcept : __ws(dev) { }

  [[nodiscard]] usize
  output_size() const noexcept
  {
    return __ready ? __len : 0;
  }

  [[nodiscard]] i32
  prepare(const convolution_descriptor &desc, const buffer<T> &kernel) noexcept
  {
    __ready = false;
    if ( desc.input_shape.size() != 1 || desc.kernel_shape.size() != 1 || unsigned(desc.mode) > unsigned(convolution_mode::circular) )
      return cl::invalid_value;
    const usize n = desc.input_shape[0], m = desc.kernel_shape[0];
    if ( n > max_count || m > max_count ) return cl::invalid_value;
    __circular = desc.mode == convolution_mode::circular;
    if ( __circular
         && (desc.period.size() != 1 || !desc.period[0] || desc.period[0] > max_count || n > desc.period[0] || m > desc.period[0]) )
      return cl::invalid_value;
    if ( !n || !m ) {
      __len = 0;
      __ready = true;
      return 0;
    }
    if ( !__circular && (m - 1 > max_count - n || (desc.mode == convolution_mode::valid && n < m)) ) return cl::invalid_value;
    auto &p = __ws.work;
    if ( i32 e = p.check(m, kernel) ) return e;
    __n = static_cast<u32>(n);
    __m = static_cast<u32>(m);
    __reverse = desc.correlation;
    __len = __circular ? static_cast<u32>(desc.period[0]) : __n + __m - 1;
    __crop = 0;
    __padded = __len;
    if ( !__circular ) {
      __padded = 1;
      while ( __padded < __len ) __padded *= 2;
      if ( desc.mode == convolution_mode::valid ) {
        __crop = __m - 1;
        __len = __n - __crop;
      } else if ( desc.mode == convolution_mode::same ) {
        __crop = (__m - 1) / 2;
        __len = __n;
      }
    }
    // NOTE: short filters avoid two transforms and the padded row transfers
    __direct = m <= (n >= 4096 ? 128 : 64);
    if ( __direct ) {
      if ( i32 e = __grow(__filter, m) ) return e;
      if ( i32 e = kernel.copy_to(p.device(), __filter, m) ) return e;
    } else {
      if ( i32 e = __ws.prepare(__padded) ) return e;
      if ( i32 e = __grow(__coefficients, __padded / 2 + 1) ) return e;
      if ( i32 e = __grow(__time, __padded) ) return e;
      if ( i32 e = p.template launch<__convolve::source>("mc_pad", __padded, kernel.storage(), __time.storage(), __m, __padded, __padded,
                                                         __reverse, __circular) )
        return e;
      if ( i32 e = rfft(__ws, __time, __coefficients, __padded) ) return e;
    }
    __ready = true;
    return 0;
  }

  [[nodiscard]] i32
  execute(const buffer<T> &in, buffer<T> &out, usize batches = 1) noexcept
  {
    if ( !__ready ) return cl::invalid_operation;
    if ( !__len || !batches ) return 0;
    if ( batches > max_count / __n || batches > max_count / __len ) return cl::invalid_value;
    auto &p = __ws.work;
    const u32 count = static_cast<u32>(batches * __len);
    if ( i32 e = p.check(batches * __n, in) ) return e;
    if ( i32 e = p.check(count, out) ) return e;
    if ( __direct ) {
      const bool alias = &in == &out;
      if ( alias )
        if ( i32 e = __grow(__time, count) ) return e;
      if ( i32 e = p.template launch<__convolve::source>("mc_direct", count, in.storage(), __filter.storage(),
                                                         alias ? __time.storage() : out.storage(), __n, __m, __len, count, __crop,
                                                         __reverse, __circular) )
        return e;
      return alias ? __time.copy_to(p.device(), out, count) : 0;
    }
    if ( batches > max_count / __padded ) return cl::invalid_value;
    const u32 bins = __padded / 2 + 1, padded = static_cast<u32>(batches * __padded), packed = static_cast<u32>(batches * bins);
    if ( i32 e = __grow(__time, padded) ) return e;
    if ( i32 e = __grow(__spectrum, packed) ) return e;
    if ( __n != __padded )
      if ( i32 e = p.template launch<__convolve::source>("mc_pad", padded, in.storage(), __time.storage(), __n, __padded, padded, 0u, 0u) )
        return e;
    if ( i32 e = rfft(__ws, __n == __padded ? in : __time, __spectrum, __padded, normalization::backward, batches) ) return e;
    if ( i32 e = p.template launch<__convolve::source>("mc_product", packed, __spectrum.storage(), __coefficients.storage(), packed, bins) )
      return e;
    if ( i32 e = irfft(__ws, __spectrum, __len == __padded ? out : __time, __padded, normalization::backward, batches) ) return e;
    if ( __len == __padded ) return 0;
    return p.template launch<__convolve::source>("mc_crop", count, __time.storage(), out.storage(), __len, __padded, count, __crop);
  }
};
}      // namespace micron::math::fft::gpu
