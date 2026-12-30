//  copyright since 2026 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file

#include "../../src/math/trig.hpp"

#include <fenv.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace
{
namespace ie = micron::math::ieee;
namespace trig = micron::math::mkbits::trig_ns;

struct results {
  u64 count = 0;
  u64 different[3]{};
  u32 worst[3]{};
};

[[gnu::noinline]] bool
check(u32 bits, results &stats)
{
  const float x = ie::from_bits<float>(bits);
  const float actual[] = { micron::math::sin(x), micron::math::cos(x), micron::math::tan(x) };
  // NOTE: use the wider reference to avoid comparing two single precision approximations
  const float ref[] = { float(::sin(double(x))), float(::cos(double(x))), float(::tan(double(x))) };
  float s, c;
  trig::sincos(x, s, c);
  if ( ie::to_bits(s) != ie::to_bits(actual[0]) || ie::to_bits(c) != ie::to_bits(actual[1]) ) {
    printf("sincos mismatch at %08x\n", bits);
    return false;
  }
  for ( int i = 0; i < 3; ++i ) {
    const u32 a = ie::to_bits(actual[i]), b = ie::to_bits(ref[i]);
    const u32 error = a > b ? a - b : b - a;
    if ( error > 1 || (a >> 31) != (b >> 31) || (i != 2 && (a & 0x7fffffffu) > 0x3f800000u) ) {
      constexpr const char *names[] = { "sin", "cos", "tan" };
      printf("%s input %08x actual %08x expected %08x ulp %u\n", names[i], bits, a, b, error);
      return false;
    }
    stats.different[i] += error != 0;
    if ( error > stats.worst[i] ) stats.worst[i] = error;
  }
  ++stats.count;
  return true;
}

bool
directed()
{
  // NOTE: a biased quotient can select an adjacent half wave under directed rounding
  constexpr int modes[] = { FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO };
  constexpr u32 inputs[] = { 0x39000000u, 0x3e000000u, 0x3f800000u, 0x3fc90fdbu, 0x40490fdbu, 0x437ce5f1u, 0x49800000u, 0x7f7fffffu };
  results stats;
  const int initial = fegetround();
  bool pass = true;
  for ( int mode : modes ) {
    if ( fesetround(mode) != 0 ) pass = false;
    for ( u32 bits : inputs )
      if ( !check(bits, stats) || !check(bits | 0x80000000u, stats) ) pass = false;
  }
  return fesetround(initial) == 0 && pass;
}

bool
sweep(results &stats)
{
  // NOTE: include the nearest float and both neighbors of every half pi multiple below the unfused cutoff
  constexpr double half_pi = 0x1.921fb54442d18p+0;
  for ( u32 k = 1; k * half_pi < 0x1p20; ++k ) {
    const u32 center = ie::to_bits(float(k * half_pi));
    for ( u32 i = center - 1; i <= center + 1; ++i )
      if ( !check(i, stats) || !check(i | 0x80000000u, stats) ) return false;
  }
  // NOTE: sweep both signs across every exponent including subnormal inputs
  u32 seed = 0x65bca339u;
  for ( u32 e = 0; e < 255; ++e ) {
    for ( unsigned n = 0; n < 2048; ++n ) {
      seed ^= seed << 13;
      seed ^= seed >> 17;
      seed ^= seed << 5;
      const u32 bits = (e << 23) | (seed & 0x7fffffu);
      if ( !check(bits, stats) || !check(bits | 0x80000000u, stats) ) return false;
    }
  }
  return true;
}
}

int
main(int argc, char **argv)
{
  if ( !directed() ) return 6;
  results stats;
  if ( argc == 1 ) {
    if ( !sweep(stats) ) return 6;
  } else if ( argc == 2 && strcmp(argv[1], "--all") == 0 ) {
    for ( u32 i = 0; i < 0x7f800000u; ++i )
      if ( !check(i, stats) || !check(i | 0x80000000u, stats) ) return 6;
  } else {
    printf("usage %s [--all]\n", argv[0]);
    return 6;
  }
  printf("sin cos tan over %llu inputs\n", (unsigned long long)stats.count);
  for ( int i = 0; i < 3; ++i ) printf("max ulp %u differing %llu\n", stats.worst[i], (unsigned long long)stats.different[i]);
  return 1;
}
