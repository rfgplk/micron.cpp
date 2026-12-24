//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../__bits/__masked_load.hpp"
#include "../types.hpp"

namespace micron
{
namespace simd
{

__micron_diagnostic_push __micron_diagnostic_ignored("-Wignored-attributes") __micron_diagnostic_ignored("-Wpedantic")
    __micron_diagnostic_ignored("-Wpsabi")
    //%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
    // load/aligned loads
    template<is_simd_type B>
    inline B load(B *ptr)
{
  if constexpr ( micron::is_same_v<B, i128> ) {
    return _mm_load_si128(static_cast<const i128 *>(__builtin_assume_aligned(ptr, 16)));
  } else if constexpr ( micron::is_same_v<B, f128> ) {
    return _mm_load_ps(reinterpret_cast<const float *>(__builtin_assume_aligned(ptr, 16)));
  } else if constexpr ( micron::is_same_v<B, d128> ) {
    return _mm_load_pd(reinterpret_cast<const double *>(__builtin_assume_aligned(ptr, 16)));
  } else if constexpr ( micron::is_same_v<B, i256> ) {
    return _mm256_load_si256(static_cast<const i256 *>(__builtin_assume_aligned(ptr, 32)));
  } else if constexpr ( micron::is_same_v<B, f256> ) {
    return _mm256_load_ps(reinterpret_cast<const float *>(__builtin_assume_aligned(ptr, 32)));
  } else if constexpr ( micron::is_same_v<B, d256> ) {
    return _mm256_load_pd(reinterpret_cast<const double *>(__builtin_assume_aligned(ptr, 32)));
  } else if constexpr ( micron::is_same_v<B, i512> ) {
    return _mm512_load_si512(ptr);
  } else if constexpr ( micron::is_same_v<B, f512> ) {
    return _mm512_load_ps(ptr);
  } else if constexpr ( micron::is_same_v<B, d512> ) {
    return _mm512_load_pd(ptr);
  } else {
    static_assert(!sizeof(B), "unsupported SIMD load type");
  }
}

template<is_simd_type B>
inline B
load(B &ref)
{
  return load<B>(&ref);
}

template<is_simd_type B, typename T>
  requires(!is_simd_type<T>)
inline B
load(T *ptr)
{
  if constexpr ( micron::is_same_v<B, i128> ) {
    return _mm_load_si128(reinterpret_cast<const i128 *>(__builtin_assume_aligned(ptr, 16)));
  } else if constexpr ( micron::is_same_v<B, f128> ) {
    return _mm_load_ps(reinterpret_cast<const float *>(__builtin_assume_aligned(ptr, 16)));
  } else if constexpr ( micron::is_same_v<B, d128> ) {
    return _mm_load_pd(reinterpret_cast<const double *>(__builtin_assume_aligned(ptr, 16)));
  } else if constexpr ( micron::is_same_v<B, i256> ) {
    return _mm256_load_si256(reinterpret_cast<const i256 *>(__builtin_assume_aligned(ptr, 32)));
  } else if constexpr ( micron::is_same_v<B, f256> ) {
    return _mm256_load_ps(reinterpret_cast<const float *>(__builtin_assume_aligned(ptr, 32)));
  } else if constexpr ( micron::is_same_v<B, d256> ) {
    return _mm256_load_pd(reinterpret_cast<const double *>(__builtin_assume_aligned(ptr, 32)));
  } else if constexpr ( micron::is_same_v<B, i512> ) {
    return _mm512_load_si512(ptr);
  } else if constexpr ( micron::is_same_v<B, f512> ) {
    return _mm512_load_ps(ptr);
  } else if constexpr ( micron::is_same_v<B, d512> ) {
    return _mm512_load_pd(ptr);
  } else {
    static_assert(!sizeof(B), "unsupported SIMD load type");
  }
}

template<is_simd_type B, typename T>
  requires(!is_simd_type<T>)
inline B
load(T &ref)
{
  return load<B, T>(&ref);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// loadu/unaligned loads

template<is_simd_type B>
inline B
loadu(B *ptr)
{
  if constexpr ( micron::is_same_v<B, i128> ) {
    return _mm_loadu_si128(ptr);
  } else if constexpr ( micron::is_same_v<B, f128> ) {
    return _mm_loadu_ps(reinterpret_cast<const float *>(ptr));
  } else if constexpr ( micron::is_same_v<B, d128> ) {
    return _mm_loadu_pd(reinterpret_cast<const double *>(ptr));
  } else if constexpr ( micron::is_same_v<B, i256> ) {
    return _mm256_loadu_si256(ptr);
  } else if constexpr ( micron::is_same_v<B, f256> ) {
    return _mm256_loadu_ps(reinterpret_cast<const float *>(ptr));
  } else if constexpr ( micron::is_same_v<B, d256> ) {
    return _mm256_loadu_pd(reinterpret_cast<const double *>(ptr));
  } else if constexpr ( micron::is_same_v<B, i512> ) {
    return _mm512_loadu_si512(ptr);
  } else if constexpr ( micron::is_same_v<B, f512> ) {
    return _mm512_loadu_ps(ptr);
  } else if constexpr ( micron::is_same_v<B, d512> ) {
    return _mm512_loadu_pd(ptr);
  } else {
    static_assert(!sizeof(B), "unsupported SIMD load type");
  }
}

template<is_simd_type B>
inline B
loadu(B &ref)
{
  return loadu<B>(&ref);
}

template<is_simd_type B, typename T>
  requires(!is_simd_type<T>)
inline B
loadu(T *ptr)
{
  if constexpr ( micron::is_same_v<B, i128> ) {
    return _mm_loadu_si128(reinterpret_cast<const i128 *>(ptr));
  } else if constexpr ( micron::is_same_v<B, f128> ) {
    return _mm_loadu_ps(reinterpret_cast<const float *>(ptr));
  } else if constexpr ( micron::is_same_v<B, d128> ) {
    return _mm_loadu_pd(reinterpret_cast<const double *>(ptr));
  } else if constexpr ( micron::is_same_v<B, i256> ) {
    return _mm256_loadu_si256(reinterpret_cast<const i256 *>(ptr));
  } else if constexpr ( micron::is_same_v<B, f256> ) {
    return _mm256_loadu_ps(reinterpret_cast<const float *>(ptr));
  } else if constexpr ( micron::is_same_v<B, d256> ) {
    return _mm256_loadu_pd(reinterpret_cast<const double *>(ptr));
  } else if constexpr ( micron::is_same_v<B, i512> ) {
    return _mm512_loadu_si512(ptr);
  } else if constexpr ( micron::is_same_v<B, f512> ) {
    return _mm512_loadu_ps(ptr);
  } else if constexpr ( micron::is_same_v<B, d512> ) {
    return _mm512_loadu_pd(ptr);
  } else {
    static_assert(!sizeof(B), "unsupported SIMD load type");
  }
}

template<is_simd_type B, typename T>
  requires(!is_simd_type<T>)
inline B
loadu(const T *ptr)
{
  if constexpr ( micron::is_same_v<B, i128> ) {
    return _mm_loadu_si128(reinterpret_cast<const i128 *>(ptr));
  } else if constexpr ( micron::is_same_v<B, f128> ) {
    return _mm_loadu_ps(reinterpret_cast<const float *>(ptr));
  } else if constexpr ( micron::is_same_v<B, d128> ) {
    return _mm_loadu_pd(reinterpret_cast<const double *>(ptr));
  } else if constexpr ( micron::is_same_v<B, i256> ) {
    return _mm256_loadu_si256(reinterpret_cast<const i256 *>(ptr));
  } else if constexpr ( micron::is_same_v<B, f256> ) {
    return _mm256_loadu_ps(reinterpret_cast<const float *>(ptr));
  } else if constexpr ( micron::is_same_v<B, d256> ) {
    return _mm256_loadu_pd(reinterpret_cast<const double *>(ptr));
  } else if constexpr ( micron::is_same_v<B, i512> ) {
    return _mm512_loadu_si512(ptr);
  } else if constexpr ( micron::is_same_v<B, f512> ) {
    return _mm512_loadu_ps(ptr);
  } else if constexpr ( micron::is_same_v<B, d512> ) {
    return _mm512_loadu_pd(ptr);
  } else {
    static_assert(!sizeof(B), "unsupported SIMD load type");
  }
}

template<is_simd_type B, typename T>
  requires(!is_simd_type<T>)
inline B
loadu(T &ref)
{
  return loadu<B, T>(&ref);
}

template<typename T>
inline i128
loadu_16(T *ptr)
{
  return _mm_loadu_si16(ptr);
}

template<typename T>
inline i128
loadu_16(T &ref)
{
  return loadu_16(&ref);
}

template<typename T>
inline i128
loadu_32(T *ptr)
{
  return _mm_loadu_si32(ptr);
}

template<typename T>
inline i128
loadu_32(T &ref)
{
  return loadu_32(&ref);
}

template<typename T>
inline i128
loadu_64(T *ptr)
{
  return _mm_loadu_si64(ptr);
}

template<typename T>
inline i128
loadu_64(T &ref)
{
  return loadu_64(&ref);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// scalar loads

inline f128
load_scalar(float *ptr)
{
  return _mm_load_ss(ptr);
}

inline f128
load_scalar(float &ref)
{
  return load_scalar(&ref);
}

inline d128
load_scalar(double *ptr)
{
  return _mm_load_sd(ptr);
}

inline d128
load_scalar(double &ref)
{
  return load_scalar(&ref);
}

template<typename T>
inline i128
loadl_64(T *ptr)
{
  return _mm_loadl_epi64(reinterpret_cast<i128 *>(ptr));
}

template<typename T>
inline i128
loadl_64(T &ref)
{
  return loadl_64(&ref);
}

inline d128
loadl_pd(d128 dst, double *ptr)
{
  return _mm_loadl_pd(dst, ptr);
}

inline d128
loadl_pd(d128 dst, double &ref)
{
  return loadl_pd(dst, &ref);
}

inline f128
loadl_pi(f128 dst, __m64 *ptr)
{
  return _mm_loadl_pi(dst, ptr);
}

inline f128
loadl_pi(f128 dst, __m64 &ref)
{
  return loadl_pi(dst, &ref);
}

inline d128
loadh_pd(d128 dst, double *ptr)
{
  return _mm_loadh_pd(dst, ptr);
}

inline d128
loadh_pd(d128 dst, double &ref)
{
  return loadh_pd(dst, &ref);
}

inline f128
loadh_pi(f128 dst, __m64 *ptr)
{
  return _mm_loadh_pi(dst, ptr);
}

inline f128
loadh_pi(f128 dst, __m64 &ref)
{
  return loadh_pi(dst, &ref);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// streaming loads

template<is_simd_type B>
inline B
stream_load(void *ptr)
{
  static_assert(micron::is_same_v<B, i128> || micron::is_same_v<B, i256>);
#if defined(__micron_x86_sse4_1)
  if constexpr ( micron::is_same_v<B, i128> ) return _mm_stream_load_si128(static_cast<i128 *>(ptr));
#endif
#if defined(__micron_x86_avx2)
  if constexpr ( micron::is_same_v<B, i256> ) return _mm256_stream_load_si256(static_cast<i256 *>(ptr));
#endif
  return load<B>(static_cast<B *>(ptr));
}

template<is_simd_type B>
inline B
stream_load(B *ptr)
{
  return stream_load<B>(static_cast<void *>(ptr));
}

template<is_simd_type B>
inline B
stream_load(B &ref)
{
  return stream_load<B>(&ref);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%
// broadcasts

inline f256
broadcast_ss(float *ptr)
{
  return _mm256_broadcast_ss(ptr);
}

inline f256
broadcast_ss(float &ref)
{
  return broadcast_ss(&ref);
}

inline d256
broadcast_sd(double *ptr)
{
  return _mm256_broadcast_sd(ptr);
}

inline d256
broadcast_sd(double &ref)
{
  return broadcast_sd(&ref);
}

inline f256
broadcast_ps(f128 *ptr)
{
  return _mm256_broadcast_ps(ptr);
}

inline f256
broadcast_ps(f128 &ref)
{
  return broadcast_ps(&ref);
}

inline d256
broadcast_pd(d128 *ptr)
{
  return _mm256_broadcast_pd(ptr);
}

inline d256
broadcast_pd(d128 &ref)
{
  return broadcast_pd(&ref);
}

inline i256
broadcast_si128(i128 *ptr)
{
  return _mm256_broadcastsi128_si256(*ptr);
}

inline i256
broadcast_si128(i128 &ref)
{
  return broadcast_si128(&ref);
}

template<is_simd_type B>
inline B
broadcast_8(i128 src)
{
  if constexpr ( micron::is_same_v<B, i128> ) {
#if defined(__micron_x86_avx2)
    return _mm_broadcastb_epi8(src);
#else
    i8 low;
    __builtin_memcpy(&low, &src, sizeof(low));
    return _mm_set1_epi8(low);
#endif
  }
  if constexpr ( micron::is_same_v<B, i256> ) {
    return _mm256_broadcastb_epi8(src);
  }
}

template<is_simd_type B>
inline B
broadcast_16(i128 src)
{
  if constexpr ( micron::is_same_v<B, i128> ) {
#if defined(__micron_x86_avx2)
    return _mm_broadcastw_epi16(src);
#else
    i16 low;
    __builtin_memcpy(&low, &src, sizeof(low));
    return _mm_set1_epi16(low);
#endif
  }
  if constexpr ( micron::is_same_v<B, i256> ) {
    return _mm256_broadcastw_epi16(src);
  }
}

template<is_simd_type B>
inline B
broadcast_32(i128 src)
{
  if constexpr ( micron::is_same_v<B, i128> ) {
#if defined(__micron_x86_avx2)
    return _mm_broadcastd_epi32(src);
#else
    i32 low;
    __builtin_memcpy(&low, &src, sizeof(low));
    return _mm_set1_epi32(low);
#endif
  }
  if constexpr ( micron::is_same_v<B, i256> ) {
    return _mm256_broadcastd_epi32(src);
  }
}

template<is_simd_type B>
inline B
broadcast_64(i128 src)
{
  if constexpr ( micron::is_same_v<B, i128> ) {
#if defined(__micron_x86_avx2)
    return _mm_broadcastq_epi64(src);
#else
    i64 low;
    __builtin_memcpy(&low, &src, sizeof(low));
    return _mm_set1_epi64x(low);
#endif
  }
  if constexpr ( micron::is_same_v<B, i256> ) {
    return _mm256_broadcastq_epi64(src);
  }
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// masked loads

template<is_simd_type B>
inline B
maskload_32(int *ptr, B mask)
{
  static_assert(micron::is_same_v<B, i128> || micron::is_same_v<B, i256>);
#if defined(__micron_x86_avx2)
  if constexpr ( sizeof(B) == 16 )
    return __builtin_bit_cast(
        B, __builtin_ia32_maskloadd(reinterpret_cast<const __bits::__v4si *>(ptr), __builtin_bit_cast(__bits::__v4si, mask)));
  else
    return __builtin_bit_cast(
        B, __builtin_ia32_maskloadd256(reinterpret_cast<const __bits::__v8si *>(ptr), __builtin_bit_cast(__bits::__v8si, mask)));
#else
  return __bits::__maskload<B>(ptr, mask);
#endif
}

template<is_simd_type B>
inline B
maskload_32(int &ref, B mask)
{
  return maskload_32(&ref, mask);
}

template<is_simd_type B>
inline B
maskload_64(long long *ptr, B mask)
{
  static_assert(micron::is_same_v<B, i128> || micron::is_same_v<B, i256>);
#if defined(__micron_x86_avx2)
  if constexpr ( sizeof(B) == 16 )
    return __builtin_bit_cast(
        B, __builtin_ia32_maskloadq(reinterpret_cast<const __bits::__v2di *>(ptr), __builtin_bit_cast(__bits::__v2di, mask)));
  else
    return __builtin_bit_cast(
        B, __builtin_ia32_maskloadq256(reinterpret_cast<const __bits::__v4di *>(ptr), __builtin_bit_cast(__bits::__v4di, mask)));
#else
  return __bits::__maskload<B>(ptr, mask);
#endif
}

template<is_simd_type B>
inline B
maskload_64(long long &ref, B mask)
{
  return maskload_64(&ref, mask);
}

template<is_simd_type B, is_simd_type M>
inline B
maskload_ps(float *ptr, M mask)
{
  static_assert(micron::is_same_v<B, f128> || micron::is_same_v<B, f256>);
#if defined(__micron_x86_avx)
  if constexpr ( sizeof(B) == 16 )
    return __builtin_bit_cast(
        B, __builtin_ia32_maskloadps(reinterpret_cast<const __bits::__v4sf *>(ptr), __builtin_bit_cast(__bits::__v4si, mask)));
  else
    return __builtin_bit_cast(
        B, __builtin_ia32_maskloadps256(reinterpret_cast<const __bits::__v8sf *>(ptr), __builtin_bit_cast(__bits::__v8si, mask)));
#else
  return __bits::__maskload<B>(ptr, mask);
#endif
}

template<is_simd_type B, is_simd_type M>
inline B
maskload_ps(float &ref, M mask)
{
  return maskload_ps<B>(&ref, mask);
}

template<is_simd_type B, is_simd_type M>
inline B
maskload_pd(double *ptr, M mask)
{
  static_assert(micron::is_same_v<B, d128> || micron::is_same_v<B, d256>);
#if defined(__micron_x86_avx)
  if constexpr ( sizeof(B) == 16 )
    return __builtin_bit_cast(
        B, __builtin_ia32_maskloadpd(reinterpret_cast<const __bits::__v2df *>(ptr), __builtin_bit_cast(__bits::__v2di, mask)));
  else
    return __builtin_bit_cast(
        B, __builtin_ia32_maskloadpd256(reinterpret_cast<const __bits::__v4df *>(ptr), __builtin_bit_cast(__bits::__v4di, mask)));
#else
  return __bits::__maskload<B>(ptr, mask);
#endif
}

template<is_simd_type B, is_simd_type M>
inline B
maskload_pd(double &ref, M mask)
{
  return maskload_pd<B>(&ref, mask);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// gathers

template<is_simd_type B, int scale>
inline B
gather_32_i32(int *base, B vindex)
{
#if defined(__micron_x86_avx2)
  if constexpr ( micron::is_same_v<B, i128> ) {
    return _mm_i32gather_epi32(base, vindex, scale);
  }
  if constexpr ( micron::is_same_v<B, i256> ) {
    return _mm256_i32gather_epi32(base, vindex, scale);
  }
#else
  return __bits::__gather<i32, scale>(B{}, base, vindex);
#endif
}

template<is_simd_type B, int scale>
inline B
gather_32_i32(int &ref, B vindex)
{
  return gather_32_i32<B, scale>(&ref, vindex);
}

template<int scale>
inline f128
gather_ps_i32(float *base, i128 vindex)
{
#if defined(__micron_x86_avx2)
  return _mm_i32gather_ps(base, vindex, scale);
#else
  return __bits::__gather<i32, scale>(f128{}, base, vindex);
#endif
}

template<int scale>
inline f128
gather_ps_i32(float &ref, i128 vindex)
{
  return gather_ps_i32<scale>(&ref, vindex);
}

template<int scale>
inline f256
gather_ps_i32(float *base, i256 vindex)
{
#if defined(__micron_x86_avx2)
  return _mm256_i32gather_ps(base, vindex, scale);
#else
  return __bits::__gather<i32, scale>(f256{}, base, vindex);
#endif
}

template<int scale>
inline f256
gather_ps_i32(float &ref, i256 vindex)
{
  return gather_ps_i32<scale>(&ref, vindex);
}

// The original 128- and 256-bit overloads differ only by return type.
// Keep both addressable. An explicit B selects either width, and the
// constrained scale-only overload defaults ambiguous calls to 128 bits.
template<is_simd_type B, int scale>
inline B
gather_64_i32(long long *base, i128 vindex)
{
  static_assert(micron::is_same_v<B, i128> || micron::is_same_v<B, i256>);
#if defined(__micron_x86_avx2)
  if constexpr ( sizeof(B) == 32 )
    return _mm256_i32gather_epi64(base, vindex, scale);
  else
    return _mm_i32gather_epi64(base, vindex, scale);
#else
  return __bits::__gather<i32, scale>(B{}, base, vindex);
#endif
}

template<is_simd_type B, int scale>
inline B
gather_pd_i32(double *base, i128 vindex)
{
  static_assert(micron::is_same_v<B, d128> || micron::is_same_v<B, d256>);
#if defined(__micron_x86_avx2)
  if constexpr ( sizeof(B) == 32 )
    return _mm256_i32gather_pd(base, vindex, scale);
  else
    return _mm_i32gather_pd(base, vindex, scale);
#else
  return __bits::__gather<i32, scale>(B{}, base, vindex);
#endif
}

template<int scale>
inline i128
gather_64_i32(long long *base, i128 vindex)
{
  return gather_64_i32<i128, scale>(base, vindex);
}

template<int scale>
  requires(scale == 1 || scale == 2 || scale == 4 || scale == 8)
inline i128
gather_64_i32(long long *base, i128 vindex)
{
  return gather_64_i32<i128, scale>(base, vindex);
}

template<int scale>
inline i128
gather_64_i32(long long &ref, i128 vindex)
{
  return gather_64_i32<i128, scale>(&ref, vindex);
}

template<int scale>
inline i256
gather_64_i32(long long *base, i128 vindex)
{
  return gather_64_i32<i256, scale>(base, vindex);
}

template<int scale>
inline i256
gather_64_i32(long long &ref, i256 vindex)
{
  return gather_64_i32<i256, scale>(&ref, _mm256_castsi256_si128(vindex));
}

template<int scale>
inline d128
gather_pd_i32(double *base, i128 vindex)
{
  return gather_pd_i32<d128, scale>(base, vindex);
}

template<int scale>
  requires(scale == 1 || scale == 2 || scale == 4 || scale == 8)
inline d128
gather_pd_i32(double *base, i128 vindex)
{
  return gather_pd_i32<d128, scale>(base, vindex);
}

template<int scale>
inline d128
gather_pd_i32(double &ref, i128 vindex)
{
  return gather_pd_i32<d128, scale>(&ref, vindex);
}

template<int scale>
  requires(scale == 1 || scale == 2 || scale == 4 || scale == 8)
inline d128
gather_pd_i32(double &ref, i128 vindex)
{
  return gather_pd_i32<d128, scale>(&ref, vindex);
}

template<int scale>
inline d256
gather_pd_i32(double *base, i128 vindex)
{
  return gather_pd_i32<d256, scale>(base, vindex);
}

template<int scale>
inline d256
gather_pd_i32(double &ref, i128 vindex)
{
  return gather_pd_i32<d256, scale>(&ref, vindex);
}

template<is_simd_type B, int scale>
inline i128
gather_32_i64(int *base, B vindex)
{
  return __bits::__gather<i64, scale>(i128{}, base, vindex);
}

template<is_simd_type B, int scale>
inline i128
gather_32_i64(int &ref, B vindex)
{
  return gather_32_i64<B, scale>(&ref, vindex);
}

template<is_simd_type B, int scale>
inline f128
gather_ps_i64(float *base, B vindex)
{
  return __bits::__gather<i64, scale>(f128{}, base, vindex);
}

template<is_simd_type B, int scale>
inline f128
gather_ps_i64(float &ref, B vindex)
{
  return gather_ps_i64<B, scale>(&ref, vindex);
}

template<is_simd_type B, int scale>
inline B
gather_64_i64(long long *base, B vindex)
{
  return __bits::__gather<i64, scale>(B{}, base, vindex);
}

template<is_simd_type B, int scale>
inline B
gather_64_i64(long long &ref, B vindex)
{
  return gather_64_i64<B, scale>(&ref, vindex);
}

template<is_simd_type B, int scale>
inline B
gather_pd_i64(double *base, B vindex)
{
  return __bits::__gather<i64, scale>(B{}, base, vindex);
}

template<is_simd_type B, int scale>
inline B
gather_pd_i64(double &ref, B vindex)
{
  return gather_pd_i64<B, scale>(&ref, vindex);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// masked gathers

template<is_simd_type B, int scale>
inline B
maskgather_32_i32(B src, int *base, B vindex, B mask)
{
#if defined(__micron_x86_avx2)
  if constexpr ( micron::is_same_v<B, i128> ) {
    return _mm_mask_i32gather_epi32(src, base, vindex, mask, scale);
  }
  if constexpr ( micron::is_same_v<B, i256> ) {
    return _mm256_mask_i32gather_epi32(src, base, vindex, mask, scale);
  }
#else
  return __bits::__gather<i32, scale, true>(src, base, vindex, mask);
#endif
}

template<is_simd_type B, int scale>
inline B
maskgather_32_i32(B src, int &ref, B vindex, B mask)
{
  return maskgather_32_i32<B, scale>(src, &ref, vindex, mask);
}

template<int scale>
inline f128
maskgather_ps_i32(f128 src, float *base, i128 vindex, f128 mask)
{
#if defined(__micron_x86_avx2)
  return _mm_mask_i32gather_ps(src, base, vindex, mask, scale);
#else
  return __bits::__gather<i32, scale, true>(src, base, vindex, mask);
#endif
}

template<int scale>
inline f128
maskgather_ps_i32(f128 src, float &ref, i128 vindex, f128 mask)
{
  return maskgather_ps_i32<scale>(src, &ref, vindex, mask);
}

template<int scale>
inline f256
maskgather_ps_i32(f256 src, float *base, i256 vindex, f256 mask)
{
#if defined(__micron_x86_avx2)
  return _mm256_mask_i32gather_ps(src, base, vindex, mask, scale);
#else
  return __bits::__gather<i32, scale, true>(src, base, vindex, mask);
#endif
}

template<int scale>
inline f256
maskgather_ps_i32(f256 src, float &ref, i256 vindex, f256 mask)
{
  return maskgather_ps_i32<scale>(src, &ref, vindex, mask);
}

template<int scale>
inline i128
maskgather_64_i32(i128 src, long long *base, i128 vindex, i128 mask)
{
#if defined(__micron_x86_avx2)
  return _mm_mask_i32gather_epi64(src, base, vindex, mask, scale);
#else
  return __bits::__gather<i32, scale, true>(src, base, vindex, mask);
#endif
}

template<int scale>
inline i128
maskgather_64_i32(i128 src, long long &ref, i128 vindex, i128 mask)
{
  return maskgather_64_i32<scale>(src, &ref, vindex, mask);
}

template<int scale>
inline i256
maskgather_64_i32(i256 src, long long *base, i128 vindex, i256 mask)
{
#if defined(__micron_x86_avx2)
  return _mm256_mask_i32gather_epi64(src, base, vindex, mask, scale);
#else
  return __bits::__gather<i32, scale, true>(src, base, vindex, mask);
#endif
}

template<int scale>
inline i256
maskgather_64_i32(i256 src, long long &ref, i128 vindex, i256 mask)
{
  return maskgather_64_i32<scale>(src, &ref, vindex, mask);
}

template<int scale>
inline d128
maskgather_pd_i32(d128 src, double *base, i128 vindex, d128 mask)
{
#if defined(__micron_x86_avx2)
  return _mm_mask_i32gather_pd(src, base, vindex, mask, scale);
#else
  return __bits::__gather<i32, scale, true>(src, base, vindex, mask);
#endif
}

template<int scale>
inline d128
maskgather_pd_i32(d128 src, double &ref, i128 vindex, d128 mask)
{
  return maskgather_pd_i32<scale>(src, &ref, vindex, mask);
}

template<int scale>
inline d256
maskgather_pd_i32(d256 src, double *base, i128 vindex, d256 mask)
{
#if defined(__micron_x86_avx2)
  return _mm256_mask_i32gather_pd(src, base, vindex, mask, scale);
#else
  return __bits::__gather<i32, scale, true>(src, base, vindex, mask);
#endif
}

template<int scale>
inline d256
maskgather_pd_i32(d256 src, double &ref, i128 vindex, d256 mask)
{
  return maskgather_pd_i32<scale>(src, &ref, vindex, mask);
}

template<is_simd_type B, int scale>
inline i128
maskgather_32_i64(i128 src, int *base, B vindex, i128 mask)
{
  return __bits::__gather<i64, scale, true>(src, base, vindex, mask);
}

template<is_simd_type B, int scale>
inline i128
maskgather_32_i64(i128 src, int &ref, B vindex, i128 mask)
{
  return maskgather_32_i64<B, scale>(src, &ref, vindex, mask);
}

template<is_simd_type B, int scale>
inline f128
maskgather_ps_i64(f128 src, float *base, B vindex, f128 mask)
{
  return __bits::__gather<i64, scale, true>(src, base, vindex, mask);
}

template<is_simd_type B, int scale>
inline f128
maskgather_ps_i64(f128 src, float &ref, B vindex, f128 mask)
{
  return maskgather_ps_i64<B, scale>(src, &ref, vindex, mask);
}

template<is_simd_type B, int scale>
inline B
maskgather_64_i64(B src, long long *base, B vindex, B mask)
{
  return __bits::__gather<i64, scale, true>(src, base, vindex, mask);
}

template<is_simd_type B, int scale>
inline B
maskgather_64_i64(B src, long long &ref, B vindex, B mask)
{
  return maskgather_64_i64<B, scale>(src, &ref, vindex, mask);
}

template<is_simd_type B, int scale>
inline B
maskgather_pd_i64(B src, double *base, B vindex, B mask)
{
  return __bits::__gather<i64, scale, true>(src, base, vindex, mask);
}

template<is_simd_type B, int scale>
inline B
maskgather_pd_i64(B src, double &ref, B vindex, B mask)
{
  return maskgather_pd_i64<B, scale>(src, &ref, vindex, mask);
}

__micron_diagnostic_pop
};      // namespace simd
};      // namespace micron
