//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/bits/__arch.hpp"

#if defined(__micron_x86_sse2) || defined(__micron_arm_neon)
#include "../../src/simd.hpp"

namespace simd_compile
{
using namespace micron::simd;

template<typename P>
P
multiply(P a, P b, typename P::lane_width s)
{
  static_assert(sizeof(P) == sizeof(typename P::bit_width));
  static_assert(alignof(P) == alignof(typename P::bit_width));
  a *= b;
  a *= s;
  return (a * b) * s;
}

template<typename P>
P
integer(P a, P b, typename P::lane_width s)
{
  auto p = multiply(a, b, s);
  auto q = mullo(a, b);
  auto r = sub(p, q);
  if constexpr ( sizeof(s) == 1 )
    return add(r, a);
  else {
    auto l = slli(r, 2);
    return srli(l, 1);
  }
}

template<typename P>
P
floating(P a, P b, P c, typename P::lane_width s, int mode)
{
  auto x = multiply(a, b, s);
  auto y = fma::fma(x, b, c);
  auto z = fma::fms(y, b, c);
  typename P::bit_width raw = fma::fmas(z, b, c);
  return micron::simd::round(raw, mode);
}

#define INSTANTIATE_SIMD(P) template P integer(P, P, P::lane_width)
#define INSTANTIATE_FLOAT(P) template P floating(P, P, P, P::lane_width, int)
INSTANTIATE_SIMD(v8);
INSTANTIATE_SIMD(v16);
INSTANTIATE_SIMD(v32);
INSTANTIATE_SIMD(v64);
INSTANTIATE_FLOAT(vfloat);
#if !defined(__micron_arch_arm32)
INSTANTIATE_FLOAT(vdouble);
#endif
#if defined(__micron_x86_avx2)
INSTANTIATE_SIMD(w8);
INSTANTIATE_SIMD(w16);
INSTANTIATE_SIMD(w32);
INSTANTIATE_SIMD(w64);
INSTANTIATE_FLOAT(wfloat);
INSTANTIATE_FLOAT(wdouble);
#endif
#if defined(__micron_x86_avx512f)
INSTANTIATE_SIMD(z8);
INSTANTIATE_SIMD(z16);
INSTANTIATE_SIMD(z32);
INSTANTIATE_SIMD(z64);
INSTANTIATE_FLOAT(zfloat);
INSTANTIATE_FLOAT(zdouble);
#endif
#undef INSTANTIATE_SIMD
#undef INSTANTIATE_FLOAT

#if defined(__micron_arm_neon)
micron::simd::i128
register_load(micron::simd::i128 *p)
{
  using I = micron::simd::i128;
  return load<I>(p) ^ load<I>(*p) ^ load<I, I>(p) ^ load<I, I>(*p) ^ loadu<I>(p) ^ loadu<I>(*p) ^ loadu<I, I>(p) ^ loadu<I, I>(*p);
}
#endif

micron::simd::i128
index(int *p, micron::simd::i128 mask, micron::simd::i128 indices)
{
  auto src = maskload_32(p, mask);
  return maskgather_32_i32<micron::simd::i128, 4>(src, p, indices, mask);
}

};      // namespace simd_compile
#endif
