
//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "simd.hpp"
#include "types.hpp"

// Hardware FMA where supported. SSE2 and ARMv7 without VFPv4 use two roundings.
#if defined(__micron_x86_sse2) || defined(__micron_arm_neon)
namespace micron::simd::fma
{

__micron_diagnostic_push __micron_diagnostic_ignored("-Wignored-attributes")

    template<is_simd_class T>
    inline typename T::bit_width __unwrap(const T &o) noexcept
{
  return static_cast<typename T::bit_width>(o);
}

template<is_simd_class T>
inline T
__wrap(typename T::bit_width r) noexcept
{
  return T(r);
}

template<typename V>
inline V
__add_product(V a, V b, V c) noexcept
{
#if defined(__micron_x86_fma)
  if constexpr ( micron::is_same_v<V, f128> ) return _mm_fmadd_ps(a, b, c);
  if constexpr ( micron::is_same_v<V, d128> ) return _mm_fmadd_pd(a, b, c);
  if constexpr ( micron::is_same_v<V, f256> ) return _mm256_fmadd_ps(a, b, c);
  if constexpr ( micron::is_same_v<V, d256> ) return _mm256_fmadd_pd(a, b, c);
#endif
#if defined(__micron_x86_avx512f)
  if constexpr ( micron::is_same_v<V, f512> ) return _mm512_fmadd_ps(a, b, c);
  if constexpr ( micron::is_same_v<V, d512> ) return _mm512_fmadd_pd(a, b, c);
#endif
#if defined(__micron_arm_fma)
  if constexpr ( micron::is_same_v<V, f128> ) return vfmaq_f32(c, a, b);
#if defined(__micron_arch_arm64)
  if constexpr ( micron::is_same_v<V, d128> ) return vfmaq_f64(c, a, b);
#endif
#endif
  return a * b + c;
}

template<typename V>
inline V
__alternating(V c) noexcept
{
  for ( usize i = 0; i < sizeof(V) / sizeof(c[0]); i += 2 ) c[i] = -c[i];
  return c;
}

template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, f128>)
inline T
fma(T &o, T &b, T &c)
{
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), __unwrap(c)));
}

#if !defined(__micron_arch_arm32)
template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, d128>)
inline T
fma(T &o, T &b, T &c)
{
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), __unwrap(c)));
}

#endif

#if defined(__micron_x86_avx)
template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, f256>)
inline T
fma(T &o, T &b, T &c)
{
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), __unwrap(c)));
}

template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, d256>)
inline T
fma(T &o, T &b, T &c)
{
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), __unwrap(c)));
}

#endif

#if defined(__micron_x86_avx512f)
template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, f512>)
inline T
fma(T &o, T &b, T &c)
{
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), __unwrap(c)));
}

template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, d512>)
inline T
fma(T &o, T &b, T &c)
{
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), __unwrap(c)));
}

#endif

template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, f128>)
inline T
fmas(T &o, T &b, T &c)
{
#if defined(__micron_x86_fma)
  return __wrap<T>(_mm_fmaddsub_ps(__unwrap(o), __unwrap(b), __unwrap(c)));
#else
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), __alternating(__unwrap(c))));
#endif
}

#if !defined(__micron_arch_arm32)
template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, d128>)
inline T
fmas(T &o, T &b, T &c)
{
#if defined(__micron_x86_fma)
  return __wrap<T>(_mm_fmaddsub_pd(__unwrap(o), __unwrap(b), __unwrap(c)));
#else
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), __alternating(__unwrap(c))));
#endif
}

#endif

#if defined(__micron_x86_avx)
template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, f256>)
inline T
fmas(T &o, T &b, T &c)
{
#if defined(__micron_x86_fma)
  return __wrap<T>(_mm256_fmaddsub_ps(__unwrap(o), __unwrap(b), __unwrap(c)));
#else
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), __alternating(__unwrap(c))));
#endif
}

template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, d256>)
inline T
fmas(T &o, T &b, T &c)
{
#if defined(__micron_x86_fma)
  return __wrap<T>(_mm256_fmaddsub_pd(__unwrap(o), __unwrap(b), __unwrap(c)));
#else
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), __alternating(__unwrap(c))));
#endif
}

#endif

#if defined(__micron_x86_avx512f)
template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, f512>)
inline T
fmas(T &o, T &b, T &c)
{
#if defined(__micron_x86_avx512f)
  return __wrap<T>(_mm512_fmaddsub_ps(__unwrap(o), __unwrap(b), __unwrap(c)));
#else
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), __alternating(__unwrap(c))));
#endif
}

template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, d512>)
inline T
fmas(T &o, T &b, T &c)
{
#if defined(__micron_x86_avx512f)
  return __wrap<T>(_mm512_fmaddsub_pd(__unwrap(o), __unwrap(b), __unwrap(c)));
#else
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), __alternating(__unwrap(c))));
#endif
}

#endif

template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, f128>)
inline T
fms(T &o, T &b, T &c)
{
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), -__unwrap(c)));
}

#if !defined(__micron_arch_arm32)
template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, d128>)
inline T
fms(T &o, T &b, T &c)
{
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), -__unwrap(c)));
}

#endif

#if defined(__micron_x86_avx)
template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, f256>)
inline T
fms(T &o, T &b, T &c)
{
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), -__unwrap(c)));
}

template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, d256>)
inline T
fms(T &o, T &b, T &c)
{
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), -__unwrap(c)));
}

#endif

#if defined(__micron_x86_avx512f)
template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, f512>)
inline T
fms(T &o, T &b, T &c)
{
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), -__unwrap(c)));
}

template<is_simd_class T>
  requires(micron::is_same_v<typename T::bit_width, d512>)
inline T
fms(T &o, T &b, T &c)
{
  return __wrap<T>(__add_product(__unwrap(o), __unwrap(b), -__unwrap(c)));
}

#endif

__micron_diagnostic_pop
};      // namespace micron::simd::fma
#endif
