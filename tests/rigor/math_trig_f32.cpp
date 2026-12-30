//  copyright since 2026 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file

#include "../../src/math/bits/trig.hpp"
#if defined(__micron_math_packed)
#include "../../src/math/mk.hpp"
#endif

namespace
{
namespace tg = micron::math::mkbits::trig_ns;
namespace ie = micron::math::ieee;

struct sample {
  u32 x, s, c, t;
};

// NOTE: round each reference directly to twenty four bits including the leading bit
constexpr sample cases[] = {
  // NOTE: tiny arguments and both reduction cutoffs
  { 0x38ffffffu, 0x38ffffffu, 0x3f800000u, 0x38ffffffu },
  { 0x39000000u, 0x39000000u, 0x3f800000u, 0x39000000u },
  { 0x39000001u, 0x39000001u, 0x3f800000u, 0x39000001u },
  { 0x497fffffu, 0x3e8ab32cu, 0x3f766d7au, 0x3e90166eu },
  { 0x49800000u, 0x3ea93666u, 0x3f719d6du, 0x3eb34973u },
  { 0x49800001u, 0x3ee42388u, 0x3f652e79u, 0x3efed5d3u },
  { 0x4f7fffffu, 0xbf5e2841u, 0x3efe6b11u, 0xbfdf89d7u },
  { 0x4f800000u, 0xbeec8981u, 0xbf630b05u, 0x3f055a3cu },
  { 0x4f800001u, 0x3ec7ae0cu, 0x3f6bba88u, 0x3ed8d9ebu },
  // NOTE: quadrant and half wave boundaries
  { 0x3f490fdau, 0x3f3504f3u, 0x3f3504f4u, 0x3f7fffffu },
  { 0x3f490fdbu, 0x3f3504f3u, 0x3f3504f3u, 0x3f800000u },
  { 0x3f490fdcu, 0x3f3504f4u, 0x3f3504f2u, 0x3f800001u },
  { 0x3fc90fdau, 0x3f800000u, 0x33a22169u, 0x4b4a1bdau },
  { 0x3fc90fdbu, 0x3f800000u, 0xb33bbd2eu, 0xcbae8a4au },
  { 0x3fc90fdcu, 0x3f800000u, 0xb42eef4cu, 0xcabb50c8u },
  { 0x40490fdau, 0x34222169u, 0xbf800000u, 0xb4222169u },
  { 0x40490fdbu, 0xb3bbbd2eu, 0xbf800000u, 0x33bbbd2eu },
  { 0x40490fdcu, 0xb4aeef4cu, 0xbf800000u, 0x34aeef4cu },
  { 0x4096cbe3u, 0xbf800000u, 0xb4f9990fu, 0x4a03487eu },
  { 0x4096cbe4u, 0xbf800000u, 0x324cde2eu, 0xcc9ff26du },
  { 0x4096cbe5u, 0xbf800000u, 0x35033379u, 0xc9f9c10bu },
  // NOTE: nearest poles and roots across exponent bands
  { 0x437ce5f0u, 0x3f800000u, 0x377fee06u, 0x478008feu },
  { 0x437ce5f1u, 0x3f800000u, 0xb18fd1deu, 0xcd63d737u },
  { 0x437ce5f2u, 0x3f800000u, 0xb78008fdu, 0xc77fee07u },
  { 0x43fce5f0u, 0x37ffee06u, 0xbf800000u, 0xb7ffee06u },
  { 0x43fce5f1u, 0xb20fd1deu, 0xbf800000u, 0x320fd1deu },
  { 0x43fce5f2u, 0xb80008fdu, 0xbf800000u, 0x380008fdu },
  { 0x4c2332e8u, 0x3f275530u, 0x3f41bdcfu, 0x3f5d1addu },
  { 0x4c2332e9u, 0xbf800000u, 0x32493de6u, 0xcca2d439u },
  { 0x4c2332eau, 0x3f275530u, 0xbf41bdcfu, 0xbf5d1addu },
  { 0x4ca332e8u, 0x3f7d4695u, 0x3e14fdf4u, 0x40d9973fu },
  { 0x4ca332e9u, 0xb2c93de6u, 0xbf800000u, 0x32c93de6u },
  { 0x4ca332eau, 0xbf7d4695u, 0x3e14fdf8u, 0xc0d9973au },
  { 0x6f79be44u, 0x3f7893a4u, 0x3e74ce3eu, 0x4081f8c5u },
  { 0x6f79be45u, 0x3f800000u, 0xb0ddeea9u, 0xce13a60eu },
  { 0x6f79be46u, 0x3f7893a4u, 0xbe74ce3fu, 0xc081f8c5u },
  { 0x6ff9be44u, 0x3eedb4fcu, 0xbf62bcc6u, 0xbf063151u },
  { 0x6ff9be45u, 0xb15deea9u, 0xbf800000u, 0x315deea9u },
  { 0x6ff9be46u, 0xbeedb4fcu, 0xbf62bcc6u, 0x3f063151u },
  // NOTE: changes of digit window in the fixed point reduction
  { 0x4fffffffu, 0xbf5cc8dau, 0xbf0193afu, 0x3fda1906u },
  { 0x50000000u, 0x3f51c81cu, 0x3f12b918u, 0x3fb7030au },
  { 0x50000001u, 0x3f37de43u, 0x3f321ffau, 0x3f84208bu },
  { 0x5bffffffu, 0x3edc80b8u, 0xbf670ae0u, 0xbef45263u },
  { 0x5c000000u, 0xbefc4820u, 0xbf5ec3fau, 0x3f10f5bau },
  { 0x5c000001u, 0xbf25fab6u, 0x3f42e6f5u, 0xbf5a02acu },
  { 0x67ffffffu, 0x3f088589u, 0x3f588f21u, 0x3f2162bcu },
  { 0x68000000u, 0xbf618144u, 0xbef259e5u, 0x3fee347eu },
  { 0x68000001u, 0xbf5beab4u, 0x3f030b55u, 0xbfd6ced7u },
  { 0x73ffffffu, 0xbed4f2ddu, 0x3f68cea8u, 0xbeea29c1u },
  { 0x74000000u, 0xbf1aad18u, 0xbf4bfd0bu, 0x3f421d49u },
  { 0x74000001u, 0xbea97cdfu, 0x3f719114u, 0xbeb39d4cu },
  { 0x7f7ffffdu, 0x3f6e6617u, 0xbeba91b6u, 0xc0238f13u },
  { 0x7f7ffffeu, 0xbf24672cu, 0xbf443bd1u, 0x3f56798bu },
  { 0x7f7fffffu, 0xbf0599b3u, 0x3f5a5f96u, 0xbf1c9ecau },
};

constexpr bool
within_one(f32 value, u32 expected)
{
  const u32 actual = ie::to_bits(value);
  return actual >= expected - 1 && actual <= expected + 1;
}

constexpr bool
matches(f32 x, const sample &ref, u32 sign)
{
  f32 s, c;
  tg::sincos(x, s, c);
  if ( !within_one(s, ref.s ^ sign) || !within_one(c, ref.c) || !within_one(tg::tan(x), ref.t ^ sign) ) return false;
  return ie::to_bits(s) == ie::to_bits(tg::sin(x)) && ie::to_bits(c) == ie::to_bits(tg::cos(x));
}

constexpr bool
boundaries()
{
  constexpr u32 signs[] = { 0, 0x80000000u };
  for ( u32 sign : signs ) {
    for ( const auto &ref : cases ) {
      u32 bits = ref.x ^ sign;
      if !consteval {
        // NOTE: prevent constant folding from hiding differences in runtime reduction
        volatile u32 input = bits;
        bits = input;
      }
      if ( !matches(ie::from_bits<f32>(bits), ref, sign) ) return false;
    }
  }
  return true;
}

static_assert(boundaries());

#if defined(__micron_math_packed)
template<typename V>
bool
packed()
{
  namespace mk = micron::math::mk;
  constexpr usize lanes = sizeof(V) / sizeof(f32);
  constexpr usize count = sizeof(cases) / sizeof(cases[0]);
#if defined(__micron_x86_avx2) && defined(__micron_x86_fma)
  constexpr u32 limit = 1;
#else
  constexpr u32 limit = 4;
#endif
  // NOTE: rotate every boundary through every lane beside values from different exponent bands
  constexpr u32 signs[] = { 0, 0x80000000u };
  for ( usize i = 0; i < count; ++i ) {
    for ( u32 sign : signs ) {
      u32 input[lanes], s[lanes], c[lanes], t[lanes];
      for ( usize j = 0; j < lanes; ++j ) {
        const auto &ref = cases[(i + 17 * j) % count];
        input[j] = ref.x ^ sign ^ (u32(j) << 31);
      }
      const V x = __builtin_bit_cast(V, input);
      const V sv = mk::sin(x), cv = mk::cos(x), tv = mk::tan(x);
      __builtin_memcpy(s, &sv, sizeof(V));
      __builtin_memcpy(c, &cv, sizeof(V));
      __builtin_memcpy(t, &tv, sizeof(V));
      for ( usize j = 0; j < lanes; ++j ) {
        const auto &ref = cases[(i + 17 * j) % count];
        const u32 neg = input[j] & 0x80000000u;
        if ( s[j] - (ref.s ^ neg) + limit > 2 * limit || c[j] - ref.c + limit > 2 * limit || t[j] - (ref.t ^ neg) + limit > 2 * limit )
          return false;
      }
    }
  }
#if defined(__micron_x86_avx2) || defined(__micron_arch_wasm_any)
  // NOTE: a repair in one lane must preserve the neighboring signs and subnormals
  constexpr u32 edges[] = { 0x3f800000u, 0x80000000u, 1, 0x7f800000u, 0, 0x80000001u, 0xff800000u, 0xffc12345u };
  for ( usize offset = 0; offset < 8; ++offset ) {
    u32 input[lanes], s[lanes], c[lanes], t[lanes];
    for ( usize j = 0; j < lanes; ++j ) input[j] = edges[(j + offset) % 8];
    const V x = __builtin_bit_cast(V, input);
    const V sv = mk::sin(x), cv = mk::cos(x), tv = mk::tan(x);
    __builtin_memcpy(s, &sv, sizeof(V));
    __builtin_memcpy(c, &cv, sizeof(V));
    __builtin_memcpy(t, &tv, sizeof(V));
    for ( usize j = 0; j < lanes; ++j ) {
      if ( input[j] == 0x3f800000u ) {
        if ( s[j] - 0x3f576aa4u + limit > 2 * limit || c[j] - 0x3f0a5140u + limit > 2 * limit || t[j] - 0x3fc75923u + limit > 2 * limit )
          return false;
      } else if ( (input[j] & 0x7fffffffu) >= 0x7f800000u ) {
        if ( (s[j] & 0x7fffffffu) <= 0x7f800000u || (c[j] & 0x7fffffffu) <= 0x7f800000u || (t[j] & 0x7fffffffu) <= 0x7f800000u )
          return false;
      } else if ( s[j] != input[j] || c[j] != 0x3f800000u || t[j] != input[j] ) {
        return false;
      }
    }
  }
#endif
  return true;
}
#endif

bool
special()
{
  volatile u32 small[] = { 0, 1, 0x007fffffu, 0x00800000u, 0x38ffffffu };
  volatile u32 nonfinite[] = { 0x7f800000u, 0x7f800001u, 0x7fc12345u };
  constexpr u32 signs[] = { 0, 0x80000000u };
  for ( u32 sign : signs ) {
    for ( u32 v : small ) {
      const auto x = ie::from_bits<f32>(v | sign);
      f32 s, c;
      tg::sincos(x, s, c);
      if ( ie::to_bits(s) != (v | sign) || ie::to_bits(c) != 0x3f800000u ) return false;
      if ( ie::to_bits(tg::sin(x)) != (v | sign) || ie::to_bits(tg::tan(x)) != (v | sign) || tg::cos(x) != 1 ) return false;
    }
    for ( u32 v : nonfinite ) {
      const auto x = ie::from_bits<f32>(v | sign);
      f32 s, c;
      tg::sincos(x, s, c);
      if ( !ie::is_nan(tg::sin(x)) || !ie::is_nan(tg::cos(x)) || !ie::is_nan(tg::tan(x)) ) return false;
      if ( (ie::to_bits(s) & 0x7fc00000u) != 0x7fc00000u || (ie::to_bits(c) & 0x7fc00000u) != 0x7fc00000u ) return false;
    }
  }
  return true;
}
}

int
main()
{
#if defined(__micron_math_packed)
  if ( !packed<micron::simd::f128>() ) return 6;
#if defined(__micron_x86_avx2) && defined(__micron_x86_fma)
  if ( !packed<micron::simd::f256>() ) return 6;
#endif
#endif
  return boundaries() && special() ? 1 : 6;
}
