//  copyright since 2026 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file

#include "../../src/math/bits/trig.hpp"

namespace
{
namespace tg = micron::math::mkbits::trig_ns;
namespace ie = micron::math::ieee;

template<typename F>
constexpr bool
near(F actual, F expected, i64 bound = 2)
{
  return ie::is_finite(actual) && ie::ulp_distance(actual, expected) <= bound;
}

template<typename F, int N>
bool
forward(const F (&samples)[N][4])
{
  for ( auto &row : samples ) {
    F s, c;
    tg::sincos(row[0], s, c);
    if ( !near(s, row[1]) || !near(c, row[2]) || !near(tg::tan(row[0]), row[3], 4) ) return false;
    if ( s != tg::sin(row[0]) || c != tg::cos(row[0]) ) return false;
  }
  return true;
}

template<typename F>
constexpr bool
special()
{
  constexpr F nz = F(-0.0);
  constexpr F pi = F(0x1.921fb54442d18p+1);
  constexpr F inf = ie::inf_v<F>();
  if ( ie::to_bits(tg::sin(nz)) != ie::to_bits(nz) || ie::to_bits(tg::tan(nz)) != ie::to_bits(nz) ) return false;
  if ( ie::to_bits(tg::asin(nz)) != ie::to_bits(nz) || ie::to_bits(tg::atan(nz)) != ie::to_bits(nz) ) return false;
  if ( ie::to_bits(tg::atan2(nz, F(0))) != ie::to_bits(nz) || tg::atan2(nz, nz) != -pi ) return false;
  if ( tg::atan2(-inf, -inf) != F(-0x1.2d97c7f3321d2p+1) || tg::atan2(inf, F(1)) != pi / 2 ) return false;
  if ( !ie::is_nan(tg::asin(F(2))) || !ie::is_nan(tg::acos(F(-2))) || !ie::is_nan(tg::cos(inf)) ) return false;
  return ie::is_nan(tg::atan2(ie::qnan_v<F>(), nz)) && ie::is_nan(tg::tan(inf));
}

static_assert(special<f64>() && special<f32>());
static_assert(near(tg::sin(f64(0x1.921fb54442d18p+1)), f64(0x1.1a62633145c07p-53)));
static_assert(near(tg::asin(f64(0.5)), f64(0x1.0c152382d7366p-1)));
}

int
main()
{
  // NOTE: references computed at 430 decimal digits and rounded to the target format
  constexpr f64 angles[][4] = {
    { 0x1.921fb54442d18p-1, 0x1.6a09e667f3bccp-1, 0x1.6a09e667f3bcdp-1, 0x1.fffffffffffffp-1 },
    { 0x1.921fb54442d18p+0, 0x1.0000000000000p+0, 0x1.1a62633145c07p-54, 0x1.d02967c31cdb5p+53 },
    { 0x1.921fb54442d18p+1, 0x1.1a62633145c07p-53, -0x1.0000000000000p+0, -0x1.1a62633145c07p-53 },
    { -0x1.4fb46d48435dbp+20, -0x1.1160e63a39247p-49, -0x1.0000000000000p+0, 0x1.1160e63a39247p-49 },
    { -0x1.d588ac411cd58p+19, -0x1.0000000000000p+0, 0x1.322c94a87aae6p-49, -0x1.ac18a347e8828p+48 },
    { 0x1.4b1f4c24bd07fp+28, -0x1.906b64f13340ep-42, -0x1.0000000000000p+0, 0x1.906b64f13340ep-42 },
    { 0x1.f6a4f0a8fcbe3p+29, 0x1.0000000000000p+0, 0x1.02811991582dcp-41, 0x1.fb0a38c3fe44ep+40 },
    { 0x1.fffffffffffffp+32, 0x1.a390269951a1ap-1, 0x1.25724a074707cp-1, 0x1.6e05e427d9bebp+0 },
    { 0x1.0000000000000p+33, 0x1.a39038f075705p-1, 0x1.25722fce440b7p-1, 0x1.6e0614dd2ba14p+0 },
    { 0x1.f9971cc9dbc07p+249, -0x1.95b6c5c644cbcp-14, 0x1.ffffffd7d0430p-1, -0x1.95b6c5e61ce74p-14 },
    { -0x1.9e4f202153701p+1014, -0x1.fffffffec481ap-1, 0x1.1c31bd326d3a8p-16, -0x1.cd34a250381ddp+15 },
    { 0x1.fffffffffffffp+1023, 0x1.452fc98b34e97p-8, -0x1.fffe62ecfab75p-1, -0x1.4530cfe729484p-8 },
  };
  constexpr f32 single[][4] = {
    { 0x1.921fb6p+0f, 0x1.000000p+0f, -0x1.777a5cp-25f, -0x1.5d1494p+24f },
    { 0x1.921fb6p+1f, -0x1.777a5cp-24f, -0x1.000000p+0f, 0x1.777a5cp-24f },
    { -0x1.2bc9e4p+19f, 0x1.25820ep-1f, 0x1.a38520p-1f, 0x1.6635aap-1f },
    { 0x1.fffffep+32f, -0x1.b991b4p-1f, -0x1.03275ep-1f, 0x1.b4320cp+0f },
    { 0x1.000000p+33f, 0x1.a39038p-1f, 0x1.257230p-1f, 0x1.6e0614p+0f },
    { 0x1.fffffep+127f, -0x1.0b3366p-1f, 0x1.b4bf2cp-1f, -0x1.393d94p-1f },
  };
  constexpr f64 inverse[][4] = {
    { -0x1.0000000000000p+0, -0x1.921fb54442d18p+0, 0x1.921fb54442d18p+1, -0x1.921fb54442d18p-1 },
    { -0x1.fffffffffffffp-1, -0x1.921fb50442d18p+0, 0x1.921fb52442d18p+1, -0x1.921fb54442d18p-1 },
    { -0x1.0000000000000p-1, -0x1.0c152382d7366p-1, 0x1.0c152382d7366p+1, -0x1.dac670561bb4fp-2 },
    { -0x1.fffffffffffffp-2, -0x1.0c152382d7365p-1, 0x1.0c152382d7365p+1, -0x1.dac670561bb4fp-2 },
    { 0x1.a827999fcef32p-2, 0x1.b55416c582a86p-2, 0x1.24caaf92e2277p+0, 0x1.921fb54442d18p-2 },
    { 0x1.0000000000000p-1, 0x1.0c152382d7366p-1, 0x1.0c152382d7366p+0, 0x1.dac670561bb4fp-2 },
    { 0x1.8000000000000p-1, 0x1.b235315c680dcp-1, 0x1.720a392c1d955p-1, 0x1.4978fa3269ee1p-1 },
    { 0x1.fffffffffffffp-1, 0x1.921fb50442d18p+0, 0x1.0000000000000p-26, 0x1.921fb54442d18p-1 },
    { 0x1.0000000000000p+0, 0x1.921fb54442d18p+0, 0x0.0p+0, 0x1.921fb54442d18p-1 },
  };
  if ( !forward(angles) || !forward(single) || !special<f64>() || !special<f32>() ) return 6;
  for ( auto &row : inverse ) {
    const f64 x = row[0];
    if ( !near(tg::asin(x), row[1]) || !near(tg::acos(x), row[2]) || !near(tg::atan(x), row[3]) ) return 6;
    if ( f64(f32(x)) == x ) {
      if ( !near(tg::asin(f32(x)), f32(row[1]), 1) || !near(tg::acos(f32(x)), f32(row[2]), 1) || !near(tg::atan(f32(x)), f32(row[3]), 1) )
        return 6;
    }
  }
  constexpr f64 big = 0x1.fffffffffffffp+1023;
  volatile f64 small = 0x1p-1074;
  const f64 tiny = small;
  volatile f64 angle = -479205.97605446994;
  volatile f64 inf = ie::inf_v<f64>();
  if ( !ie::is_nan(tg::tan(f64(inf))) || !near(tg::sin(f64(angle)), f64(0.0009535026185498971)) ) return 6;
  if ( !near(tg::atan2(big, big), f64(0x1.921fb54442d18p-1)) || !near(tg::atan2(-big, big / 2), f64(-0x1.1b6e192ebbe44p+0)) ) return 6;
  if ( ie::to_bits(tg::atan2(tiny, f64(1))) != 1 ) return 6;
  if ( !near(tg::atan2(tiny, tiny), f64(0x1.921fb54442d18p-1)) ) return 6;
  return 1;
}
