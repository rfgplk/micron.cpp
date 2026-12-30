//  copyright since 2026 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file

#include "../../src/math/quick.hpp"

namespace m = micron::math;
namespace mk = m::mkbits;
namespace ie = m::ieee;

template<typename F>
constexpr bool
near(F actual, F expected)
{
  if ( ie::to_bits(actual) == ie::to_bits(expected) ) return true;
  if ( !ie::is_finite(expected) ) return false;
  const F a = mk::manip::fabs(expected);
  return mk::manip::fabs(actual - expected) <= F(1e-5) * (a < 1 ? F(1) : a);
}

template<typename F>
constexpr bool
special()
{
  F zero = -F(0);
  F inf = ie::inf_v<F>(0);
  auto negative = [](F x) { return ie::to_bits(x) == ie::traits<F>::sign_mask; };
  return negative(m::quick_sin(zero)) && negative(m::quick_tan(zero)) && negative(m::quick_asin(zero)) && negative(m::quick_atan(zero))
         && negative(m::quick_sinh(zero)) && negative(m::quick_tanh(zero)) && m::quick_cosh(zero) == 1 && near(m::quick_cos(zero), F(1))
         && ie::is_nan(m::quick_sin(inf)) && ie::is_nan(m::quick_cos(-inf)) && ie::is_nan(m::quick_tan(inf))
         && ie::is_nan(m::quick_acos(F(-2))) && ie::is_nan(m::quick_asin(F(2))) && ie::is_nan(m::quick_log(F(-1)))
         && m::quick_log2(zero) == -inf && m::quick_exp(-inf) == 0 && m::quick_exp2(inf) == inf && m::quick_tanh(-inf) == -1;
}

static_assert(special<float>() && special<double>());
static_assert(near(m::quick_sin(1.0), 0.8414709848078965) && near(m::quick_cos(1.0f), 0.5403023f));
static_assert(near(m::quick_tan(1.0), 1.5574077246549023) && m::quick_exp2(-4.0) == 0.0625);

template<typename F>
bool
sweep()
{
  u64 state = 0x68c531b74a96fd21ULL;
  for ( int i = 0; i < 65536; ++i ) {
    state = state * 6364136223846793005ULL + 1;
    F x = F(double(state >> 11) * 0x1p-52 - 1);
    F angle = x * (sizeof(F) == 4 ? F(64) : F(0x1p20));
    F e = x * (sizeof(F) == 4 ? F(87) : F(708));
    F y = F(1.5) + x;
    if ( !near(m::quick_sin(angle), mk::trig_ns::sin(angle)) ) return false;
    if ( !near(m::quick_cos(angle), mk::trig_ns::cos(angle)) ) return false;
    if ( !near(m::quick_tan(x * F(65536)), mk::trig_ns::tan(x * F(65536))) ) return false;
    if ( !near(m::quick_asin(x), mk::trig_ns::asin(x)) ) return false;
    if ( !near(m::quick_acos(x), mk::trig_ns::acos(x)) ) return false;
    if ( !near(m::quick_atan(x * F(8)), mk::trig_ns::atan(x * F(8))) ) return false;
    if ( !near(m::quick_sinh(e), mk::hyp_ns::sinh(e)) ) return false;
    if ( !near(m::quick_cosh(e), mk::hyp_ns::cosh(e)) ) return false;
    if ( !near(m::quick_tanh(x * F(12)), mk::hyp_ns::tanh(x * F(12))) ) return false;
    if ( !near(m::quick_exp(e), mk::exp_ns::exp(e)) ) return false;
    if ( !near(m::quick_exp2(e), mk::exp_ns::exp2(e)) ) return false;
    if ( !near(m::quick_log(y), mk::log_ns::log(y)) ) return false;
    if ( !near(m::quick_log2(y), mk::log_ns::log2(y)) ) return false;
  }
  F pole = F(0x1.921fb54442d18p0);
  return near(m::quick_tan(pole), mk::trig_ns::tan(pole)) && near(m::quick_sin(F(1e20)), mk::trig_ns::sin(F(1e20)));
}

template<typename F, typename Fn, typename Ref>
bool
batch(Fn fn, Ref ref, bool positive = false, bool unit = false)
{
  for ( usize n = 0; n <= 97; ++n ) {
    F in[99], out[99], expected[99];
    for ( usize i = 0; i < 99; ++i ) {
      in[i] = F(int(i) - 48) / F(8);
      out[i] = F(-100);
    }
    if ( positive )
      for ( usize i = 0; i < 99; ++i ) in[i] = F(i + 1) / F(8);
    if ( unit )
      for ( usize i = 0; i < 99; ++i ) in[i] = F(int(i) - 49) / F(49);
    in[35] = ie::qnan_v<F>();
    in[41] = ie::inf_v<F>();
    in[42] = -ie::inf_v<F>();
    in[47] = F(0x1.921fb54442d18p0);
    in[57] = positive ? F(1e-15) : F(-1e10);
    for ( usize i = 1; i <= n; ++i ) expected[i] = ref(in[i]);
    fn(in + 1, out + 1, n);
    if ( out[0] != -100 || out[n + 1] != -100 ) return false;
    fn(in + 1, in + 1, n);
    for ( usize i = 1; i <= n; ++i ) {
      if ( ie::is_nan(expected[i]) ) {
        if ( !ie::is_nan(out[i]) || !ie::is_nan(in[i]) ) return false;
      } else if ( !near(out[i], expected[i]) || !near(in[i], expected[i]) )
        return false;
    }
  }
  return true;
}

template<typename F>
[[gnu::noinline]] bool
inlined_loops(const F *in)
{
  // NOTE: independent loops expose reassociation after inlining
  F s[32], c[32], t[32];
  for ( int i = 0; i < 32; ++i ) s[i] = m::quick_sinh(in[i]);
  for ( int i = 0; i < 32; ++i ) c[i] = m::quick_cosh(in[i]);
  for ( int i = 0; i < 32; ++i ) t[i] = m::quick_tanh(in[i]);
  for ( int i = 0; i < 32; ++i )
    if ( !near(s[i], F(1.1752011936438014)) || !near(c[i], F(1.5430806348152437)) || !near(t[i], F(0.7615941559557649)) ) return false;
  return true;
}

template<typename F>
bool
check()
{
  using Fn = void (*)(const F *, F *, usize);
  F ones[32];
  volatile F one = F(1);
  for ( auto &x : ones ) x = one;
  return inlined_loops(ones) && special<F>() && sweep<F>() && batch<F>(Fn(m::quick_log<F>), mk::log_ns::log<F>, true)
         && batch<F>(Fn(m::quick_log2<F>), mk::log_ns::log2<F>, true) && batch<F>(Fn(m::quick_sinh<F>), mk::hyp_ns::sinh<F>)
         && batch<F>(Fn(m::quick_cosh<F>), mk::hyp_ns::cosh<F>) && batch<F>(Fn(m::quick_tanh<F>), mk::hyp_ns::tanh<F>)
         && batch<F>(Fn(m::quick_sin<F>), mk::trig_ns::sin<F>) && batch<F>(Fn(m::quick_cos<F>), mk::trig_ns::cos<F>)
         && batch<F>(Fn(m::quick_asin<F>), mk::trig_ns::asin<F>, false, true)
         && batch<F>(Fn(m::quick_acos<F>), mk::trig_ns::acos<F>, false, true) && batch<F>(Fn(m::quick_atan<F>), mk::trig_ns::atan<F>)
         && batch<F>(Fn(m::quick_tan<F>), mk::trig_ns::tan<F>) && batch<F>(Fn(m::quick_exp<F>), mk::exp_ns::exp<F>)
         && batch<F>(Fn(m::quick_exp2<F>), mk::exp_ns::exp2<F>);
}

int
main()
{
  return check<float>() && check<double>() && check<f32>() && check<f64>() ? 1 : 6;
}
