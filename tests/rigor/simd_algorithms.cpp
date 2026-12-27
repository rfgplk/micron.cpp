//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/memory/mman.hpp"
#include "../../src/simd.hpp"
#include "../snowball/snowball.hpp"

namespace
{
namespace s = micron::simd;

u32 seed = 0x7d13ac29;

u32
next()
{
  seed ^= seed << 13;
  seed ^= seed >> 17;
  seed ^= seed << 5;
  return seed;
}

template<typename T>
bool
scans()
{
  T a[168], b[168];
  for ( usize n = 0; n <= 145; ++n ) {
    T *p = a + (n % 11);
    for ( usize i = 0; i < n; ++i ) p[i] = b[i] = static_cast<T>(static_cast<int>(next() % 9) - 4);
    if constexpr ( micron::is_floating_point_v<T> ) {
      if ( n > 3 ) p[3] = b[3] = T(-0.0);
    }
    usize lo = 0, hi = 0, count = 0;
    usize first = n, last = n, ne = n, last_ne = n;
    for ( usize i = 0; i < n; ++i ) {
      if ( p[i] < p[lo] ) lo = i;
      if ( p[i] > p[hi] ) hi = i;
      if ( p[i] == 0 ) {
        ++count;
        if ( first == n ) first = i;
        last = i;
      } else {
        if ( ne == n ) ne = i;
        last_ne = i;
      }
    }
    if ( s::argmin(p, n) != lo || s::argmax(p, n) != hi || s::count_elem(p, n, T{}) != count ) return false;
    if ( s::find_first_elem(p, n, T{}) != first || s::find_last_elem(p, n, T{}) != last ) return false;
    if ( s::find_first_ne_elem(p, n, T{}) != ne || s::find_last_ne_elem(p, n, T{}) != last_ne ) return false;
    if ( s::find_first_of_elem(p, n, b, 1, ~usize{}) != n || s::find_first_not_of_elem(p, n, b, 0, ~usize{}) != n ) return false;
    if ( s::lexcmp_elem(p, n, b, n) != 0 ) return false;
    for ( usize m = 0; m <= 11; ++m ) {
      T pattern[12];
      for ( usize j = 0; j < m; ++j ) pattern[j] = m <= n && (m & 1) ? p[n - m + j] : static_cast<T>(next() % 4);
      usize f = n, r = n;
      if ( m <= n ) {
        for ( usize i = 0; i <= n - m; ++i ) {
          usize j = 0;
          while ( j != m && pattern[j] == p[i + j] ) ++j;
          if ( j == m ) {
            if ( f == n ) f = i;
            r = i;
          }
        }
      }
      if ( s::find_substr_elem(p, n, pattern, m) != f || s::find_last_substr_elem(p, n, pattern, m) != r ) return false;
    }
    s::reverse_elem(p, n);
    for ( usize i = 0; i < n; ++i )
      if ( p[i] != b[n - i - 1] ) return false;
    s::reverse_elem(p, n);
    if ( n ) {
      b[n - 1] = static_cast<T>(9);
      if ( s::lexcmp_elem(p, n, b, n) != (p[n - 1] < T(9) ? -1 : 1) ) return false;
    }
  }
  return true;
}

template<int Offset>
bool
aligned_bytes()
{
  i8 lo[16], hi[16], actual[16];
  for ( int i = 0; i < 16; ++i ) {
    lo[i] = static_cast<i8>(i + 1);
    hi[i] = static_cast<i8>(i + 17);
  }
  s::v8 x(__builtin_bit_cast(s::i128, hi)), y(__builtin_bit_cast(s::i128, lo));
  x.alignr<Offset>(y).get(actual);
  for ( int i = 0; i < 16; ++i )
    if ( actual[i] != (Offset + i < 32 ? Offset + i + 1 : 0) ) return false;
#if defined(__micron_x86_avx2)
  i8 lo2[32], hi2[32], actual2[32];
  for ( int i = 0; i < 32; ++i ) {
    lo2[i] = static_cast<i8>(i + 1);
    hi2[i] = static_cast<i8>(i + 33);
  }
  s::w8 a(__builtin_bit_cast(s::i256, hi2)), b(__builtin_bit_cast(s::i256, lo2));
  a.alignr<Offset>(b).get(actual2);
  for ( int i = 0; i < 32; ++i ) {
    const int j = (i & 15) + Offset;
    const int expected = j < 16 ? lo2[(i & 16) + j] : j < 32 ? hi2[(i & 16) + j - 16] : 0;
    if ( actual2[i] != expected ) return false;
  }
#endif
  return true;
}

template<typename T>
bool
network()
{
  for ( usize n = 1; n <= 256; n *= 2 ) {
    T a[256], b[256];
    for ( usize i = 0; i < n; ++i ) {
      const auto x = static_cast<T>(static_cast<int>(next() % 43) - 21);
      a[i] = x;
      usize j = i;
      while ( j && x < b[j - 1] ) {
        b[j] = b[j - 1];
        --j;
      }
      b[j] = x;
    }
    s::bitonic_sort_pow2(a, n);
    for ( usize i = 0; i < n; ++i )
      if ( a[i] != b[i] ) return false;
  }
  return true;
}

template<typename P>
bool
products()
{
  using T = typename P::lane_width;
  using V = typename P::bit_width;
  constexpr usize width = sizeof(P) / sizeof(T);
  T a[width], b[width], c[width], d[width], e[width];
  for ( int rep = 0; rep < 96; ++rep ) {
    for ( usize j = 0; j < width; ++j ) {
      a[j] = static_cast<T>((static_cast<u64>(next()) << 32) | next());
      b[j] = static_cast<T>((static_cast<u64>(next()) << 32) | next());
    }
    P x(__builtin_bit_cast(V, a)), y(__builtin_bit_cast(V, b));
    (x * y).get(c);
    s::mullo(x, y).get(d);
    (x * b[0]).get(e);
    for ( usize j = 0; j < width; ++j ) {
      const auto want = static_cast<T>(static_cast<u64>(a[j]) * b[j]);
      if ( c[j] != want || d[j] != want || e[j] != static_cast<T>(static_cast<u64>(a[j]) * b[0]) ) return false;
    }
  }
  return true;
}

#if defined(__micron_x86_avx2)
template<typename P>
bool
comparison_masks()
{
  using T = typename P::lane_width;
  using V = typename P::bit_width;
  constexpr usize width = sizeof(P) / sizeof(T);
  T a[width] = {};
  P x(__builtin_bit_cast(V, a));
  for ( usize j = 0; j < width; ++j ) {
    a[j] = 1;
    P y(__builtin_bit_cast(V, a));
    a[j] = 0;
    const auto bit = u32(1) << j;
    if ( static_cast<u32>(x != y) != bit || static_cast<u32>(x < y) != bit || static_cast<u32>(y > x) != bit ) return false;
    if ( (x == y) != (x >= y) || (x == y) != (y <= x) || (x == y) == (x == x) ) return false;
  }
  return true;
}
#endif

void
masked_page()
{
  constexpr usize n = 65536;
  auto *map = micron::mmap(nullptr, 2 * n, micron::prot_read | micron::prot_write, micron::map_anonymous | micron::map_private, -1, 0);
  sb::require(!micron::mmap_failed(map));
  auto *boundary = reinterpret_cast<byte *>(map) + n;
  sb::require(micron::mprotect(boundary, n, micron::prot_none) == 0);
  auto *p = reinterpret_cast<int *>(boundary) - 2;
  p[0] = 17;
  p[1] = 23;
  int m[4] = { -1, -2147483647 - 1, 1, 0 }, idx[4] = { 1, 0, 2, 3 };
  auto mask = __builtin_bit_cast(s::i128, m), index = __builtin_bit_cast(s::i128, idx);
  auto v = s::maskload_32(p, mask);
  int r[4];
  s::v32(v).get(r);
  sb::require(r[0] == 17 && r[1] == 23 && r[2] == 0 && r[3] == 0);
  s::v32(s::maskgather_32_i32<s::i128, 4>(mask, p, index, mask)).get(r);
  sb::require(r[0] == 23 && r[1] == 17 && r[2] == 1 && r[3] == 0);
  i64 order[2] = { 1, 0 };
  s::v32(s::gather_32_i64<s::i128, 4>(p, __builtin_bit_cast(s::i128, order))).get(r);
  sb::require(r[0] == 23 && r[1] == 17 && r[2] == 0 && r[3] == 0);

  auto *fp = reinterpret_cast<float *>(boundary) - 2;
  fp[0] = 2.5f;
  fp[1] = 3.5f;
  const auto fm = __builtin_bit_cast(s::f128, mask);
  auto loaded = s::maskload_ps<s::f128>(fp, mask);
  sb::require(loaded[0] == 2.5f && loaded[1] == 3.5f && loaded[2] == 0 && loaded[3] == 0);
  auto gathered = s::maskgather_ps_i32<4>(s::f128{ 8, 8, 8, 8 }, fp, index, fm);
  sb::require(gathered[0] == 3.5f && gathered[1] == 2.5f && gathered[2] == 8 && gathered[3] == 8);

  auto *wide = reinterpret_cast<long long *>(boundary) - 1;
  *wide = 0x100000005LL;
  i64 m64[2] = { -1, 1 }, r64[2];
  s::v64(s::maskload_64(wide, __builtin_bit_cast(s::i128, m64))).get(r64);
  sb::require(r64[0] == 0x100000005LL && r64[1] == 0);
  auto *text = reinterpret_cast<char *>(boundary) - 128;
  text[127] = 0;
  for ( int i = 126; i >= 0; --i ) text[i] = 'a';
  for ( usize j = 0; j < 128; ++j ) sb::require(s::sse_strlen(text + j) == 127 - j);
  sb::require(micron::munmap(map, n * 2) == 0);
}
}      // namespace

int
main()
{
  sb::test_case("element scans, first tied extrema and overlapping substrings");
  sb::require(scans<u8>());
  sb::require(scans<i16>());
  sb::require(scans<u32>());
  sb::require(scans<i64>());
  sb::require(scans<float>());
  sb::require(scans<double>());
  sb::end_test_case();

  sb::test_case("unsigned full-width quake ratios");
  for ( usize n = 0; n <= 80; ++n ) {
    for ( usize j = 0; j <= n; ++j ) {
      u32 a[80];
      const u32 num = j & 1 ? 0x80000007u : 0xffffffffu;
      const u32 den = j & 1 ? 0x80000003u : 0x80000000u;
      for ( usize i = 0; i < n; ++i ) a[i] = i == j ? 0xffffffffu : 0x70000001u;
      usize expected = n;
      for ( usize i = 1; i < n; ++i )
        if ( static_cast<u64>(a[i]) * den > static_cast<u64>(a[i - 1]) * num ) {
          expected = i - 1;
          break;
        }
      sb::require(s::first_quake_violation(a, n, num, den) == expected);
    }
  }
  sb::end_test_case();

  sb::test_case("repeating byte operations including in-place tails");
  {
    byte a[131], b[131], dst[131];
    for ( usize i = 0; i < 131; ++i ) {
      a[i] = static_cast<byte>(next());
      b[i] = static_cast<byte>(next());
    }
    for ( usize n = 0; n < 131; ++n ) {
      for ( usize m = 0; m < 131; ++m ) {
        s::xor_bytes_cycle(dst, a, n, b, m);
        for ( usize i = 0; i < n; ++i ) sb::require(dst[i] == (m ? a[i] ^ b[i % m] : a[i]));
        s::and_bytes_cycle(dst, a, n, b, m);
        s::or_bytes_cycle(dst, dst, n, b, m);
        for ( usize i = 0; i < n; ++i ) sb::require(dst[i] == (m ? b[i % m] : a[i]));
      }
    }
  }
  sb::end_test_case();

  sb::test_case("bitonic networks against insertion sort");
  sb::require(network<u16>() && network<i32>() && network<u32>() && network<float>() && network<double>());
#if !defined(__micron_fast_math)
  {
    float a[64];
    for ( usize i = 0; i < 64; ++i ) a[i] = i & 1 ? -0.0f : 0.0f;
    s::bitonic_sort_pow2(a, 64);
    usize negatives = 0;
    for ( float x : a ) negatives += __builtin_bit_cast(u32, x) >> 31;
    sb::require(negatives == 32);
    a[2] = __builtin_nanf("");
    a[3] = -1;
    sb::require(s::argmin(a, 64) == 3 && s::count_elem(a, 64, a[2]) == 0);
    a[0] = a[2];
    sb::require(s::argmin(a, 64) == 0);
  }
#endif
  sb::end_test_case();

#if defined(__micron_arm_neon) && defined(__micron_arch_arm64) && !defined(__micron_fast_math)
  sb::test_case("AArch64 NEON extrema, reductions and absolute differences");
  {
    namespace arm = s::__bits;
    volatile float nan = __builtin_nanf("");
    const arm::float32x4_t a{ nan, 7, -0.0f, 0.0f }, b{ 5, nan, 0.0f, -0.0f };
    const auto lo = arm::vminq_f32(a, b), hi = arm::vmaxq_f32(a, b);
    for ( int i = 0; i < 2; ++i ) {
      sb::require(__builtin_isnan(lo[i]) && __builtin_isnan(hi[i]));
      sb::require(__builtin_signbit(lo[2 + i]) && !__builtin_signbit(hi[2 + i]));
    }
    sb::require(__builtin_isnan(arm::vminvq_f32(a)) && __builtin_isnan(arm::vmaxvq_f32(b)));
    const arm::float64x2_t c{ nan, -0.0 }, d{ 2, 0.0 };
    const auto lower = arm::vminq_f64(c, d), upper = arm::vmaxq_f64(d, c);
    sb::require(__builtin_isnan(lower[0]) && __builtin_isnan(upper[0]));
    sb::require(__builtin_signbit(lower[1]) && !__builtin_signbit(upper[1]));
    sb::require(__builtin_isnan(arm::vminvq_f64(c)) && __builtin_isnan(arm::vmaxvq_f64(c)));
    const arm::int32x4_t low{ -0x7fffffff - 1, 0, 0, 0 }, high{ 0x7fffffff, 0, 0, 0 };
    sb::require(static_cast<u32>(arm::vabdq_s32(low, high)[0]) == 0xffffffffu);
    sb::require(!__builtin_signbit(arm::vabdq_f32(a, b)[2]) && !__builtin_signbit(arm::vabdq_f64(c, d)[1]));
    // FADDP adds adjacent pairs before combining them.
    sb::require(arm::vaddvq_f32(arm::float32x4_t{ 0x1p30f, 1, -0x1p30f, 1 }) == 0);
    volatile float large = 0x1p30f;
    sb::require(arm::vaddvq_f32(arm::float32x4_t{ large, 1, -large, 1 }) == 0);
    sb::require(arm::vaddvq_s32(arm::int32x4_t{ 0x7fffffff, 2, 1, -2 }) == (-0x7fffffff - 1));
  }
  sb::end_test_case();
#endif

  sb::test_case("packet alignment across both inputs and zero fill");
  sb::require(aligned_bytes<0>() && aligned_bytes<3>() && aligned_bytes<15>() && aligned_bytes<16>());
  sb::require(aligned_bytes<17>() && aligned_bytes<31>() && aligned_bytes<32>());
  sb::end_test_case();

  sb::test_case("packet products modulo lane width");
  sb::require(products<s::v8>() && products<s::v16>() && products<s::v32>() && products<s::v64>());
#if defined(__micron_x86_avx2)
  sb::require(products<s::w8>() && products<s::w16>() && products<s::w32>() && products<s::w64>());
#endif
#if defined(__micron_x86_avx512f)
  sb::require(products<s::z8>() && products<s::z16>() && products<s::z32>() && products<s::z64>());
#endif
  sb::end_test_case();

  sb::test_case("comparison masks and horizontal arithmetic");
  {
    i64 a[2] = { -9, 0x112233445566LL }, b[2] = { 2, 0x112233445566LL };
    const s::v64 x(__builtin_bit_cast(s::i128, a)), y(__builtin_bit_cast(s::i128, b));
#if defined(__micron_arm_neon)
    // NEON comparison operators use one bit per dword, movemask one per byte.
    sb::require((x < y) == 3 && (x == y) == 12);
#else
    sb::require((x < y) == 0xff && (x == y) == 0xff00);
#endif
    sb::require(x.movemask() == 0xff);
#if defined(__micron_x86_avx2)
    sb::require(comparison_masks<s::w8>() && comparison_masks<s::w16>() && comparison_masks<s::w32>() && comparison_masks<s::w64>());
#endif
#if defined(__micron_x86_ssse3) || defined(__micron_arm_neon)
    i16 p[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, q[8] = { -3, 10, 4, 5, 8, 9, 2, 11 }, out[8];
    s::v16 u(__builtin_bit_cast(s::i128, p)), v(__builtin_bit_cast(s::i128, q));
    s::hadd(u, v).get(out);
    for ( int j = 0; j < 4; ++j ) {
      sb::require(out[j] == p[2 * j] + p[2 * j + 1]);
      sb::require(out[j + 4] == q[2 * j] + q[2 * j + 1]);
    }
    s::unpackhi(u, v).get(out);
    for ( int j = 0; j < 4; ++j ) sb::require(out[2 * j] == p[4 + j] && out[2 * j + 1] == q[4 + j]);
#endif
  }
  sb::end_test_case();

  sb::test_case("rotates and double shifts mask per-lane counts");
  {
    i32 a[4] = { -9, 0x11223344, -7, 0x12345678 };
    i32 b[4] = { 71, -88, 123, 4321 }, c[4] = { 0, 3, 32, 67 };
    s::v32 x(__builtin_bit_cast(s::i128, a)), y(__builtin_bit_cast(s::i128, b)), n(__builtin_bit_cast(s::i128, c));
    i32 l[4], r[4], f[4], g[4], m[4];
    s::rolv(x, n).get(l);
    s::rorv(x, n).get(r);
    s::shldv(x, y, n).get(f);
    s::shrdv(x, y, n).get(g);
    s::mask_slli_32(y, 5, x, 3).get(m);
    for ( int j = 0; j < 4; ++j ) {
      const auto p = static_cast<u32>(a[j]), q = static_cast<u32>(b[j]);
      const auto shift = c[j] & 31;
      sb::require(static_cast<u32>(l[j]) == (shift ? (p << shift) | (p >> (32 - shift)) : p));
      sb::require(static_cast<u32>(r[j]) == (shift ? (p >> shift) | (p << (32 - shift)) : p));
      sb::require(static_cast<u32>(f[j]) == (shift ? (p << shift) | (q >> (32 - shift)) : p));
      sb::require(static_cast<u32>(g[j]) == (shift ? (p >> shift) | (q << (32 - shift)) : p));
      sb::require(static_cast<u32>(m[j]) == (j & 1 ? q : p << 3));
    }
  }
  sb::end_test_case();

  sb::test_case("floating packet multiplication, FMA, alternating signs and rounding modes");
  {
    s::f128 a = { 2, 3, 4, 5 }, b = { -2.5f, -1.5f, 0.5f, 1.5f };
    s::vfloat x(a), y(b), z(a);
    s::f128 prod = x * 2.0f, plus = s::fma::fma(x, y, z), minus = s::fma::fms(x, y, z), alt = s::fma::fmas(x, y, z);
    for ( int i = 0; i < 4; ++i ) {
      sb::require(prod[i] == a[i] * 2);
      sb::require(plus[i] == a[i] * b[i] + a[i] && minus[i] == a[i] * b[i] - a[i]);
      sb::require(alt[i] == (i & 1 ? plus[i] : minus[i]));
    }
    const float ref[4][4] = { { -2, -2, 0, 2 }, { -3, -2, 0, 1 }, { -2, -1, 1, 2 }, { -2, -1, 0, 1 } };
    for ( int mode = 0; mode < 4; ++mode ) {
      const auto r = s::round(b, mode);
      for ( int j = 0; j < 4; ++j ) sb::require(r[j] == ref[mode][j]);
      const auto scalar = s::round_ss(a, b, mode | 8);
      sb::require(scalar[0] == r[0] && scalar[1] == a[1] && scalar[2] == a[2] && scalar[3] == a[3]);
    }
  }
  sb::end_test_case();

  sb::test_case("short aligned strings and masked-off lanes crossing an unreadable page");
  alignas(64) char small[3] = { 'x', 'y', 0 };
  sb::require(s::sse_strlen(small) == 2);
  alignas(64) char tail[67] = {};
  for ( usize len = 0; len < sizeof(tail); ++len ) {
    tail[len] = '\0';
    for ( usize off = 0; off <= len; ++off ) sb::require(s::sse_strlen(tail + off) == len - off);
    tail[len] = 'a';
  }
  masked_page();
  sb::end_test_case();
  return 1;
}
