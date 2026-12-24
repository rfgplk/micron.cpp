//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../../bits/__arch.hpp"
#include "../simd.hpp"

namespace micron
{
namespace simd
{

__micron_diagnostic_push __micron_diagnostic_ignored("-Wignored-attributes")

    // Each count is masked before use as a C++ shift count. Rotates and funnel
    // shifts wrap modulo lane size. Ordinary shifts saturate at the lane size.
    template<typename U, bool Left, bool Arithmetic, bool Funnel, typename T, typename C>
    inline T __shift_lanes(T &a, T &b, C count)
{
  using B = typename T::bit_width;
  typedef U V __attribute__((vector_size(sizeof(B))));
  constexpr U width = sizeof(U) * 8;
  const V x = __builtin_bit_cast(V, static_cast<B>(a));
  V n{};
  if constexpr ( micron::is_integral_v<C> )
    n += static_cast<U>(count);
  else
    n = __builtin_bit_cast(V, static_cast<B>(count));

  if constexpr ( Funnel ) {
    const V y = __builtin_bit_cast(V, static_cast<B>(b));
    n &= width - 1;
    const V other = (-n) & (width - 1);
    const V merged = Left ? (x << n) | (y >> other) : (x >> n) | (y << other);
    return __builtin_bit_cast(B, (n == 0) ? x : merged);
  } else if constexpr ( Arithmetic ) {
    using S = micron::make_signed_t<U>;
    typedef S SV __attribute__((vector_size(sizeof(B))));
    n = (n < width) ? n : width - 1;
    return __builtin_bit_cast(B, __builtin_bit_cast(SV, x) >> __builtin_bit_cast(SV, n));
  } else {
    const V safe = n & (width - 1);
    const V shifted = Left ? x << safe : x >> safe;
    return __builtin_bit_cast(B, (n < width) ? shifted : V{});
  }
}

template<typename U, typename T, typename M>
inline T
__merge_mask(T src, M mask, T value)
{
  using B = typename T::bit_width;
  typedef U V __attribute__((vector_size(sizeof(B))));
  V out = __builtin_bit_cast(V, static_cast<B>(src));
  const V lanes = __builtin_bit_cast(V, static_cast<B>(value));
  for ( usize i = 0; i < sizeof(B) / sizeof(U); ++i )
    if ( (static_cast<u64>(mask) >> i) & 1 ) out[i] = lanes[i];
  return __builtin_bit_cast(B, out);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// byteshifts

template<int imm8, is_simd_class T>
inline T
byte_shift_left(T &o)
{
  if constexpr ( micron::is_same_v<typename T::bit_width, i128> ) {
    return _mm_bslli_si128(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i256> ) {

    return _mm256_alignr_epi8(o, _mm256_setzero_si256(), 16 - imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i512> ) {
    static_assert(!sizeof(T), "512-bit byte_shift_left has no micron intrinsic");
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<int imm8, is_simd_class T>
inline T
byte_shift_right(T &o)
{
  if constexpr ( micron::is_same_v<typename T::bit_width, i128> ) {
    return _mm_bsrli_si128(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i256> ) {

    return _mm256_alignr_epi8(_mm256_setzero_si256(), o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i512> ) {
    static_assert(!sizeof(T), "512-bit byte_shift_right has no micron intrinsic");
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// shift lefts

template<int imm8, is_simd_class T>
inline T
slli_si(T &o)
{
  return byte_shift_left<imm8>(o);
}

template<int imm8, is_simd_class T>
inline T
srli_si(T &o)
{
  return byte_shift_right<imm8>(o);
}

template<is_simd_class T>
inline T
sll_16(T &o, i128 count)
{
  return __shift_lanes<u16, true, false, false>(o, o, static_cast<u64>(count[0]) > 16 ? 16 : static_cast<unsigned>(count[0]));
}

template<is_simd_class T>
inline T
sll_32(T &o, i128 count)
{
  return __shift_lanes<u32, true, false, false>(o, o, static_cast<u64>(count[0]) > 32 ? 32 : static_cast<unsigned>(count[0]));
}

template<is_simd_class T>
inline T
sll_64(T &o, i128 count)
{
  return __shift_lanes<u64, true, false, false>(o, o, static_cast<u64>(count[0]) > 64 ? 64 : static_cast<unsigned>(count[0]));
}

template<is_simd_class T>
inline T
sll(T &o, i128 count)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v16> ) {
    return sll_16(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return sll_32(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return sll_64(o, count);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
slli_16(T &o, int imm8)
{
  if constexpr ( micron::is_same_v<typename T::bit_width, i128> ) {
    return _mm_slli_epi16(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i256> ) {
    return _mm256_slli_epi16(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i512> ) {
    return _mm512_slli_epi16(o, imm8);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
slli_32(T &o, int imm8)
{
  if constexpr ( micron::is_same_v<typename T::bit_width, i128> ) {
    return _mm_slli_epi32(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i256> ) {
    return _mm256_slli_epi32(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i512> ) {
    return _mm512_slli_epi32(o, imm8);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
slli_64(T &o, int imm8)
{
  if constexpr ( micron::is_same_v<typename T::bit_width, i128> ) {
    return _mm_slli_epi64(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i256> ) {
    return _mm256_slli_epi64(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i512> ) {
    return _mm512_slli_epi64(o, imm8);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
slli(T &o, int imm8)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v16> ) {
    return slli_16(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return slli_32(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return slli_64(o, imm8);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
sllv_16(T &o, T &count)
{
  return __shift_lanes<u16, true, false, false>(o, o, count);
}

template<is_simd_class T>
inline T
sllv_32(T &o, T &count)
{
  return __shift_lanes<u32, true, false, false>(o, o, count);
}

template<is_simd_class T>
inline T
sllv_64(T &o, T &count)
{
  return __shift_lanes<u64, true, false, false>(o, o, count);
}

template<is_simd_class T>
inline T
sllv(T &o, T &count)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v16> ) {
    return sllv_16(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return sllv_32(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return sllv_64(o, count);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// shift rights

template<is_simd_class T>
inline T
srl_16(T &o, i128 count)
{
  return __shift_lanes<u16, false, false, false>(o, o, static_cast<u64>(count[0]) > 16 ? 16 : static_cast<unsigned>(count[0]));
}

template<is_simd_class T>
inline T
srl_32(T &o, i128 count)
{
  return __shift_lanes<u32, false, false, false>(o, o, static_cast<u64>(count[0]) > 32 ? 32 : static_cast<unsigned>(count[0]));
}

template<is_simd_class T>
inline T
srl_64(T &o, i128 count)
{
  return __shift_lanes<u64, false, false, false>(o, o, static_cast<u64>(count[0]) > 64 ? 64 : static_cast<unsigned>(count[0]));
}

template<is_simd_class T>
inline T
srl(T &o, i128 count)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v16> ) {
    return srl_16(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return srl_32(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return srl_64(o, count);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
srli_16(T &o, int imm8)
{
  if constexpr ( micron::is_same_v<typename T::bit_width, i128> ) {
    return _mm_srli_epi16(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i256> ) {
    return _mm256_srli_epi16(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i512> ) {
    return _mm512_srli_epi16(o, imm8);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
srli_32(T &o, int imm8)
{
  if constexpr ( micron::is_same_v<typename T::bit_width, i128> ) {
    return _mm_srli_epi32(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i256> ) {
    return _mm256_srli_epi32(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i512> ) {
    return _mm512_srli_epi32(o, imm8);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
srli_64(T &o, int imm8)
{
  if constexpr ( micron::is_same_v<typename T::bit_width, i128> ) {
    return _mm_srli_epi64(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i256> ) {
    return _mm256_srli_epi64(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i512> ) {
    return _mm512_srli_epi64(o, imm8);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
srli(T &o, int imm8)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v16> ) {
    return srli_16(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return srli_32(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return srli_64(o, imm8);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
srlv_16(T &o, T &count)
{
  return __shift_lanes<u16, false, false, false>(o, o, count);
}

template<is_simd_class T>
inline T
srlv_32(T &o, T &count)
{
  return __shift_lanes<u32, false, false, false>(o, o, count);
}

template<is_simd_class T>
inline T
srlv_64(T &o, T &count)
{
  return __shift_lanes<u64, false, false, false>(o, o, count);
}

template<is_simd_class T>
inline T
srlv(T &o, T &count)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v16> ) {
    return srlv_16(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return srlv_32(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return srlv_64(o, count);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
sra_16(T &o, i128 count)
{
  return __shift_lanes<u16, false, true, false>(o, o, static_cast<u64>(count[0]) > 16 ? 16 : static_cast<unsigned>(count[0]));
}

template<is_simd_class T>
inline T
sra_32(T &o, i128 count)
{
  return __shift_lanes<u32, false, true, false>(o, o, static_cast<u64>(count[0]) > 32 ? 32 : static_cast<unsigned>(count[0]));
}

template<is_simd_class T>
inline T
sra_64(T &o, i128 count)
{
  return __shift_lanes<u64, false, true, false>(o, o, static_cast<u64>(count[0]) > 64 ? 64 : static_cast<unsigned>(count[0]));
}

template<is_simd_class T>
inline T
sra(T &o, i128 count)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v16> ) {
    return sra_16(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return sra_32(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return sra_64(o, count);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
srai_16(T &o, int imm8)
{
  if constexpr ( micron::is_same_v<typename T::bit_width, i128> ) {
    return _mm_srai_epi16(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i256> ) {
    return _mm256_srai_epi16(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i512> ) {
    return _mm512_srai_epi16(o, imm8);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
srai_32(T &o, int imm8)
{
  if constexpr ( micron::is_same_v<typename T::bit_width, i128> ) {
    return _mm_srai_epi32(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i256> ) {
    return _mm256_srai_epi32(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::bit_width, i512> ) {
    return _mm512_srai_epi32(o, imm8);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
srai_64(T &o, int imm8)
{
  return __shift_lanes<u64, false, true, false>(o, o, imm8);
}

template<is_simd_class T>
inline T
srai(T &o, int imm8)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v16> ) {
    return srai_16(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return srai_32(o, imm8);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return srai_64(o, imm8);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
srav_16(T &o, T &count)
{
  return __shift_lanes<u16, false, true, false>(o, o, count);
}

template<is_simd_class T>
inline T
srav_32(T &o, T &count)
{
  return __shift_lanes<u32, false, true, false>(o, o, count);
}

template<is_simd_class T>
inline T
srav_64(T &o, T &count)
{
  return __shift_lanes<u64, false, true, false>(o, o, count);
}

template<is_simd_class T>
inline T
srav(T &o, T &count)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v16> ) {
    return srav_16(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return srav_32(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return srav_64(o, count);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// rotates

template<int imm8, is_simd_class T>
inline T
rol_32(T &o)
{
  return __shift_lanes<u32, true, false, true>(o, o, imm8);
}

template<int imm8, is_simd_class T>
inline T
rol_64(T &o)
{
  return __shift_lanes<u64, true, false, true>(o, o, imm8);
}

template<int imm8, is_simd_class T>
inline T
rol(T &o)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return rol_32<imm8>(o);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return rol_64<imm8>(o);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
rolv_32(T &o, T &count)
{
  return __shift_lanes<u32, true, false, true>(o, o, count);
}

template<is_simd_class T>
inline T
rolv_64(T &o, T &count)
{
  return __shift_lanes<u64, true, false, true>(o, o, count);
}

template<is_simd_class T>
inline T
rolv(T &o, T &count)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return rolv_32(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return rolv_64(o, count);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<int imm8, is_simd_class T>
inline T
ror_32(T &o)
{
  return __shift_lanes<u32, false, false, true>(o, o, imm8);
}

template<int imm8, is_simd_class T>
inline T
ror_64(T &o)
{
  return __shift_lanes<u64, false, false, true>(o, o, imm8);
}

template<int imm8, is_simd_class T>
inline T
ror(T &o)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return ror_32<imm8>(o);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return ror_64<imm8>(o);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
rorv_32(T &o, T &count)
{
  return __shift_lanes<u32, false, false, true>(o, o, count);
}

template<is_simd_class T>
inline T
rorv_64(T &o, T &count)
{
  return __shift_lanes<u64, false, false, true>(o, o, count);
}

template<is_simd_class T>
inline T
rorv(T &o, T &count)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return rorv_32(o, count);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return rorv_64(o, count);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// double width shleft

template<int imm8, is_simd_class T>
inline T
shldi_16(T &a, T &b)
{
  return __shift_lanes<u16, true, false, true>(a, b, imm8);
}

template<int imm8, is_simd_class T>
inline T
shldi_32(T &a, T &b)
{
  return __shift_lanes<u32, true, false, true>(a, b, imm8);
}

template<int imm8, is_simd_class T>
inline T
shldi_64(T &a, T &b)
{
  return __shift_lanes<u64, true, false, true>(a, b, imm8);
}

template<int imm8, is_simd_class T>
inline T
shldi(T &a, T &b)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v16> ) {
    return shldi_16<imm8>(a, b);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return shldi_32<imm8>(a, b);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return shldi_64<imm8>(a, b);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
shldv_16(T &a, T &b, T &c)
{
  return __shift_lanes<u16, true, false, true>(a, b, c);
}

template<is_simd_class T>
inline T
shldv_32(T &a, T &b, T &c)
{
  return __shift_lanes<u32, true, false, true>(a, b, c);
}

template<is_simd_class T>
inline T
shldv_64(T &a, T &b, T &c)
{
  return __shift_lanes<u64, true, false, true>(a, b, c);
}

template<is_simd_class T>
inline T
shldv(T &a, T &b, T &c)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v16> ) {
    return shldv_16(a, b, c);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return shldv_32(a, b, c);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return shldv_64(a, b, c);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// double width shift right

template<int imm8, is_simd_class T>
inline T
shrdi_16(T &a, T &b)
{
  return __shift_lanes<u16, false, false, true>(a, b, imm8);
}

template<int imm8, is_simd_class T>
inline T
shrdi_32(T &a, T &b)
{
  return __shift_lanes<u32, false, false, true>(a, b, imm8);
}

template<int imm8, is_simd_class T>
inline T
shrdi_64(T &a, T &b)
{
  return __shift_lanes<u64, false, false, true>(a, b, imm8);
}

template<int imm8, is_simd_class T>
inline T
shrdi(T &a, T &b)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v16> ) {
    return shrdi_16<imm8>(a, b);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return shrdi_32<imm8>(a, b);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return shrdi_64<imm8>(a, b);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

template<is_simd_class T>
inline T
shrdv_16(T &a, T &b, T &c)
{
  return __shift_lanes<u16, false, false, true>(a, b, c);
}

template<is_simd_class T>
inline T
shrdv_32(T &a, T &b, T &c)
{
  return __shift_lanes<u32, false, false, true>(a, b, c);
}

template<is_simd_class T>
inline T
shrdv_64(T &a, T &b, T &c)
{
  return __shift_lanes<u64, false, false, true>(a, b, c);
}

template<is_simd_class T>
inline T
shrdv(T &a, T &b, T &c)
{
  if constexpr ( micron::is_same_v<typename T::lane_width, __v16> ) {
    return shrdv_16(a, b, c);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v32> ) {
    return shrdv_32(a, b, c);
  } else if constexpr ( micron::is_same_v<typename T::lane_width, __v64> ) {
    return shrdv_64(a, b, c);
  } else {
    static_assert(!sizeof(T), "unsupported simd lane width");
  }
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// masks (avx512ext)

template<is_simd_class T, typename M>
inline T
mask_slli_16(T &src, M k, T &o, int imm8)
{
  return __merge_mask<u16>(src, k, slli_16(o, imm8));
}

template<is_simd_class T, typename M>
inline T
maskz_slli_16(M k, T &o, int imm8)
{
  return __merge_mask<u16>(T{}, k, slli_16(o, imm8));
}

template<is_simd_class T, typename M>
inline T
mask_slli_32(T &src, M k, T &o, int imm8)
{
  return __merge_mask<u32>(src, k, slli_32(o, imm8));
}

template<is_simd_class T, typename M>
inline T
maskz_slli_32(M k, T &o, int imm8)
{
  return __merge_mask<u32>(T{}, k, slli_32(o, imm8));
}

template<is_simd_class T, typename M>
inline T
mask_slli_64(T &src, M k, T &o, int imm8)
{
  return __merge_mask<u64>(src, k, slli_64(o, imm8));
}

template<is_simd_class T, typename M>
inline T
maskz_slli_64(M k, T &o, int imm8)
{
  return __merge_mask<u64>(T{}, k, slli_64(o, imm8));
}

template<is_simd_class T, typename M>
inline T
mask_srli_16(T &src, M k, T &o, int imm8)
{
  return __merge_mask<u16>(src, k, srli_16(o, imm8));
}

template<is_simd_class T, typename M>
inline T
maskz_srli_16(M k, T &o, int imm8)
{
  return __merge_mask<u16>(T{}, k, srli_16(o, imm8));
}

template<is_simd_class T, typename M>
inline T
mask_srli_32(T &src, M k, T &o, int imm8)
{
  return __merge_mask<u32>(src, k, srli_32(o, imm8));
}

template<is_simd_class T, typename M>
inline T
maskz_srli_32(M k, T &o, int imm8)
{
  return __merge_mask<u32>(T{}, k, srli_32(o, imm8));
}

template<is_simd_class T, typename M>
inline T
mask_srli_64(T &src, M k, T &o, int imm8)
{
  return __merge_mask<u64>(src, k, srli_64(o, imm8));
}

template<is_simd_class T, typename M>
inline T
maskz_srli_64(M k, T &o, int imm8)
{
  return __merge_mask<u64>(T{}, k, srli_64(o, imm8));
}

template<is_simd_class T, typename M>
inline T
mask_srai_16(T &src, M k, T &o, int imm8)
{
  return __merge_mask<u16>(src, k, srai_16(o, imm8));
}

template<is_simd_class T, typename M>
inline T
maskz_srai_16(M k, T &o, int imm8)
{
  return __merge_mask<u16>(T{}, k, srai_16(o, imm8));
}

template<is_simd_class T, typename M>
inline T
mask_srai_32(T &src, M k, T &o, int imm8)
{
  return __merge_mask<u32>(src, k, srai_32(o, imm8));
}

template<is_simd_class T, typename M>
inline T
maskz_srai_32(M k, T &o, int imm8)
{
  return __merge_mask<u32>(T{}, k, srai_32(o, imm8));
}

template<is_simd_class T, typename M>
inline T
mask_srai_64(T &src, M k, T &o, int imm8)
{
  return __merge_mask<u64>(src, k, srai_64(o, imm8));
}

template<is_simd_class T, typename M>
inline T
maskz_srai_64(M k, T &o, int imm8)
{
  return __merge_mask<u64>(T{}, k, srai_64(o, imm8));
}

template<int imm8, is_simd_class T, typename M>
inline T
mask_rol_32(T &src, M k, T &o)
{
  return __merge_mask<u32>(src, k, rol_32<imm8>(o));
}

template<int imm8, is_simd_class T, typename M>
inline T
maskz_rol_32(M k, T &o)
{
  return __merge_mask<u32>(T{}, k, rol_32<imm8>(o));
}

template<int imm8, is_simd_class T, typename M>
inline T
mask_rol_64(T &src, M k, T &o)
{
  return __merge_mask<u64>(src, k, rol_64<imm8>(o));
}

template<int imm8, is_simd_class T, typename M>
inline T
maskz_rol_64(M k, T &o)
{
  return __merge_mask<u64>(T{}, k, rol_64<imm8>(o));
}

template<int imm8, is_simd_class T, typename M>
inline T
mask_ror_32(T &src, M k, T &o)
{
  return __merge_mask<u32>(src, k, ror_32<imm8>(o));
}

template<int imm8, is_simd_class T, typename M>
inline T
maskz_ror_32(M k, T &o)
{
  return __merge_mask<u32>(T{}, k, ror_32<imm8>(o));
}

template<int imm8, is_simd_class T, typename M>
inline T
mask_ror_64(T &src, M k, T &o)
{
  return __merge_mask<u64>(src, k, ror_64<imm8>(o));
}

template<int imm8, is_simd_class T, typename M>
inline T
maskz_ror_64(M k, T &o)
{
  return __merge_mask<u64>(T{}, k, ror_64<imm8>(o));
}

template<int imm8, is_simd_class T, typename M>
inline T
mask_shldi_64(T &src, M k, T &a, T &b)
{
  return __merge_mask<u64>(src, k, shldi_64<imm8>(a, b));
}

template<int imm8, is_simd_class T, typename M>
inline T
maskz_shldi_64(M k, T &a, T &b)
{
  return __merge_mask<u64>(T{}, k, shldi_64<imm8>(a, b));
}

template<int imm8, is_simd_class T, typename M>
inline T
mask_shrdi_64(T &src, M k, T &a, T &b)
{
  return __merge_mask<u64>(src, k, shrdi_64<imm8>(a, b));
}

template<int imm8, is_simd_class T, typename M>
inline T
maskz_shrdi_64(M k, T &a, T &b)
{
  return __merge_mask<u64>(T{}, k, shrdi_64<imm8>(a, b));
}

__micron_diagnostic_pop
};      // namespace simd
};      // namespace micron
