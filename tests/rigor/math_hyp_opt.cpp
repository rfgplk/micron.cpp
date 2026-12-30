//  copyright since 2026 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file

#include "../../src/math/bits/hyp.hpp"
#include "../../src/math/bits/pow.hpp"
#include "../snowball/snowball.hpp"

namespace mk = micron::math::mkbits;
namespace ieee = micron::math::ieee;

namespace
{

template<typename F>
F
input(F x)
{
  volatile F v = x;
  return v;
}

template<typename F>
bool
near(F x, F expected, u64 bound = 2)
{
  const auto a = ieee::to_bits(x);
  const auto b = ieee::to_bits(expected);
  return (a < b ? b - a : a - b) <= bound;
}

}

static_assert(mk::exp_ns::exp_f64(0.0) == 1.0);
static_assert(mk::log_ns::log2_f64(0x1p-1074) == -1074.0);
static_assert(mk::hyp_ns::cosh_f32(0.0f) == 1.0f);
static_assert(mk::hyp_ns::acosh_f64(1.0) == 0.0);

int
main()
{
  // NOTE: round each reference once at the target precision
  sb::test_case("exponential reduction boundaries");
  sb::require_true(near(mk::exp_ns::exp_f64(input(f64(0x1.62e42fefa39efp+9))), f64(0x1.fffffffffff2ap+1023)));
  sb::require_true(near(mk::exp_ns::exp_f64(input(f64(0x1.6900000000000p+5))), f64(0x1.12ae5b1faa8a6p+65)));
  sb::require_true(near(mk::exp_ns::exp2_f64(input(f64(0x1.fffeb851eb852p+9))), f64(0x1.fc769e9b9c396p+1023)));
  sb::require_true(near(mk::exp_ns::exp2_f64(input(f64(0x1.0000000000000p-6))), f64(0x1.02c9a3e778061p+0)));
  sb::require_true(near(mk::exp_ns::exp10_f64(input(f64(0x1.3440c49ba5e35p+8))), f64(0x1.fdfb41f9167d7p+1023)));
  sb::require_true(near(mk::exp_ns::exp10_f64(input(f64(0x1.3480000000000p+6))), f64(0x1.26d2a36a40f28p+256)));
  sb::require_true(near(mk::exp_ns::expm1_f64(input(f64(0x1.6872b020c49bap-7))), f64(0x1.6a701095c93bcp-7)));
  sb::require_true(near(mk::exp_ns::expm1_f64(input(f64(-0x1.a16616b54e2b0p-7))), f64(-0x1.9ec06a5bf06a0p-7)));
  sb::require_true(near(mk::exp_ns::expm1_f64(input(f64(0x1.0000000000000p-3))), f64(0x1.10b022db7ae68p-3)));
  sb::require_true(near(mk::exp_ns::expm1_f64(input(f64(-0x1.8000000000000p-1))), f64(-0x1.0e25f8a081941p-1)));
  sb::end_test_case();

  sb::test_case("logarithm bin boundaries");
  sb::require_true(near(mk::log_ns::log_f64(input(f64(0x1.6000000000000p-1))), f64(-0x1.7fafa3bd8151cp-2)));
  sb::require_true(near(mk::log_ns::log_f64(input(f64(0x1.fc00000000000p-1))), f64(-0x1.010157588de71p-7)));
  sb::require_true(near(mk::log_ns::log_f64(input(f64(0x1.0200000000000p+0))), f64(0x1.fe02a6b106789p-8)));
  sb::require_true(near(mk::log_ns::log_f64(input(f64(0x1.6000000000000p+0))), f64(0x1.4618bc21c5ec2p-2)));
  sb::require_true(near(mk::log_ns::log_f64(input(f64(0x1.b400000000000p+0))), f64(0x1.109f39e2d4c97p-1)));
  sb::require_true(near(mk::log_ns::log1p_f64(input(f64(0x1.5810624dd2f1bp-7))), f64(0x1.56452c74f0b1ap-7)));
  sb::require_true(near(mk::log_ns::log1p_f64(input(f64(-0x1.6147ae147ae14p-1))), f64(-0x1.2bd2a5db2fda1p+0)));
  sb::require_true(near(mk::log_ns::log1p_f64(input(f64(0x1.3c28f5c28f5c3p+0))), f64(0x1.9bc5819945ce2p-1)));
  sb::require_true(near(mk::log_ns::log1p_f64(input(f64(-0x1.ffffffffffc7bp-1))), f64(-0x1.deeec710ad870p+4)));
  sb::require_true(near(mk::log_ns::log2_f64(input(f64(0x1.fb645a1cac083p-1))), f64(-0x1.ab64edb2f8344p-7)));
  sb::require_true(near(mk::log_ns::log2_f64(input(f64(0x1.4800000000000p+5))), f64(0x1.56e221cd9d0cep+2)));
  sb::require_true(near(mk::log_ns::log10_f64(input(f64(0x1.fb645a1cac083p-1))), f64(-0x1.015125941b1dep-8)));
  sb::require_true(near(mk::log_ns::log10_f64(input(f64(0x1.4800000000000p+5))), f64(0x1.9cdf672020c58p+0)));
  sb::end_test_case();

  sb::test_case("hyperbolic cancellation and overflow");
  sb::require_true(near(mk::hyp_ns::sinh_f64(input(f64(0x1.ce075f6fd21ffp-7))), f64(0x1.ce0b4ac236e30p-7)));
  sb::require_true(near(mk::hyp_ns::sinh_f64(input(f64(0x1.4000000000000p+4))), f64(0x1.ceb088b68e804p+27)));
  sb::require_true(near(mk::hyp_ns::sinh_f64(input(f64(0x1.6280000000000p+9))), f64(0x1.d422d2be5dc9bp+1021)));
  sb::require_true(near(mk::hyp_ns::sinh_f64(input(f64(0x1.633ce8fb9f87dp+9))), f64(0x1.ffffffffffd3bp+1023)));
  sb::require_true(near(mk::hyp_ns::cosh_f64(input(f64(0x1.0624dd2f1a9fcp-10))), f64(0x1.000008637bdc1p+0)));
  sb::require_true(near(mk::hyp_ns::cosh_f64(input(f64(0x1.4000000000000p+4))), f64(0x1.ceb088b68e804p+27)));
  sb::require_true(near(mk::hyp_ns::cosh_f64(input(f64(0x1.6280000000000p+9))), f64(0x1.d422d2be5dc9bp+1021)));
  sb::require_true(near(mk::hyp_ns::cosh_f64(input(f64(0x1.633ce8fb9f87dp+9))), f64(0x1.ffffffffffd3bp+1023)));
  sb::require_true(near(mk::hyp_ns::tanh_f64(input(f64(0x1.d14e3bcd35a86p-8))), f64(0x1.d14c3b6815f98p-8)));
  sb::require_true(near(mk::hyp_ns::tanh_f64(input(f64(-0x1.d2f1a9fbe76c9p-4))), f64(-0x1.d0ee8132961a3p-4)));
  sb::require_true(near(mk::hyp_ns::tanh_f64(input(f64(0x1.3000000000000p+4))), f64(0x1.fffffffffffffp-1)));
  sb::require_true(near(mk::hyp_ns::asinh_f64(input(f64(-0x1.c395810624dd3p-2))), f64(-0x1.b618b35bcbd27p-2)));
  sb::require_true(near(mk::hyp_ns::asinh_f64(input(f64(0x1.2000000000000p+0))), f64(0x1.ef2270a349924p-1)));
  sb::require_true(near(mk::hyp_ns::asinh_f64(input(f64(0x1.6e97a52467095p+509))), f64(0x1.61dd37f5ff680p+8)));
  sb::require_true(near(mk::hyp_ns::acosh_f64(input(f64(0x1.0000000000001p+0))), f64(0x1.6a09e667f3bccp-26)));
  sb::require_true(near(mk::hyp_ns::acosh_f64(input(f64(0x1.8000000000000p+0))), f64(0x1.ecc2caec5160ap-1)));
  sb::require_true(near(mk::hyp_ns::acosh_f64(input(f64(0x1.a0c46b83800cbp+549))), f64(0x1.7db7e27f1e9cep+8)));
  sb::require_true(near(mk::hyp_ns::atanh_f64(input(f64(0x1.6872b020c49bap-7))), f64(0x1.687668f6ce842p-7)));
  sb::require_true(near(mk::hyp_ns::atanh_f64(input(f64(0x1.fffffffffffffp-1))), f64(0x1.2b708872320e2p+4)));
  sb::end_test_case();

  sb::test_case("power with small logarithms and negative exponents");
  sb::require_true(near(mk::pow_ns::pow(input(0x1.01fd3d26b439ep+0), input(0x1.5e76c40e97b25p+16)), 0x1.d88aaa383019cp+1001, 1));
  sb::require_true(ieee::is_inf(mk::pow_ns::pow(input(0x1.01de9e8e8280bp+0), input(0x1.7d0701c663b4cp+16))));
  sb::require_true(mk::pow_ns::pow(input(0x1.016affef07791p+0), input(0x1.f5f2c9b60f6bp+16)) == 0x1.fffffffffffffp+1023);
  sb::require_true(near(mk::pow_ns::pow(input(f64(0x1.0000000000001p+0)), input(f64(4503599627370496.0))), f64(0x1.5bf0a8b145769p+1)));
  sb::require_true(near(mk::pow_ns::pow(input(f64(0x1.f765fd8adab9fp-1)), input(f64(411.6))), f64(0x1.eadddf35e86f3p-11)));
  sb::require_true(near(mk::pow_ns::pow(input(f64(0x1.8cccccccccccdp+1)), input(f64(-40.2))), f64(0x1.4dcb79081e9edp-66)));
  sb::end_test_case();

  sb::test_case("single precision reductions");
  sb::require_true(near(mk::exp_ns::exp_f32(input(0x1.62d70ap+6f)), f32(0x1.f977cap+127f), 1));
  sb::require_true(near(mk::exp_ns::exp2_f32(input(0x1.000c96p-6f)), f32(0x1.02c9c8p+0f), 1));
  sb::require_true(near(mk::exp_ns::expm1_f32(input(0x1.f9ad00p-4f)), f32(0x1.0d1b90p-3f), 1));
  sb::require_true(near(mk::exp_ns::exp10_f32(input(0x1.343d70p+5f)), f32(0x1.fdd5a8p+127f), 1));
  sb::require_true(near(mk::log_ns::log_f32(input(0x1.fc01a4p-1f)), f32(-0x1.009784p-7f), 1));
  sb::require_true(near(mk::log_ns::log1p_f32(input(0x1.01b550p-3f)), f32(0x1.e5799ep-4f), 1));
  sb::require_true(near(mk::log_ns::log2_f32(input(0x1.1cac08p+0f)), f32(0x1.39aa42p-3f), 1));
  sb::require_true(near(mk::log_ns::log10_f32(input(0x1.fced92p-1f)), f32(-0x1.569220p-9f), 1));
  sb::require_true(near(mk::hyp_ns::sinh_f32(input(0x1.65a9f6p+6f)), f32(0x1.fffed8p+127f), 1));
  sb::require_true(near(mk::hyp_ns::cosh_f32(input(0x1.fbe76cp-1f)), f32(0x1.88a26ap+0f), 1));
  sb::require_true(near(mk::hyp_ns::tanh_f32(input(0x1.db22d0p-7f)), f32(0x1.db1a4ap-7f), 1));
  sb::require_true(near(mk::hyp_ns::asinh_f32(input(0x1.10a138p-12f)), f32(0x1.10a138p-12f), 1));
  sb::require_true(near(mk::hyp_ns::acosh_f32(input(0x1.000002p+0f)), f32(0x1.000000p-11f), 1));
  sb::require_true(near(mk::hyp_ns::atanh_f32(input(0x1.fffffcp-1f)), f32(0x1.0a2b24p+3f), 1));
  sb::end_test_case();

  sb::test_case("powers of two and gradual underflow");
  bool ok = true;
  for ( int e = -1022; e < 1024; ++e ) {
    const f64 x = ieee::from_bits<f64>(u64(e + 1023) << 52);
    ok &= mk::log_ns::log2_f64(input(x)) == e;
    ok &= mk::exp_ns::exp2_f64(input(f64(e))) == x;
  }
  sb::require_true(ok);
  sb::require_true(ieee::to_bits(mk::hyp_ns::sinh_f64(input(0x1p-1074))) == 1);
  sb::require_true(ieee::to_bits(mk::hyp_ns::tanh_f64(input(0x1p-1074))) == 1);
  sb::require_true(ieee::to_bits(mk::hyp_ns::sinh_f32(input(0x1p-149f))) == 1);
  sb::require_true(ieee::to_bits(mk::hyp_ns::tanh_f32(input(0x1p-149f))) == 1);
  if ( input(f64(0x1p-1022)) * 0.5 != 0.0 ) {
    sb::require_true(ieee::to_bits(mk::exp_ns::exp_f64(input(-745.132))) == 1);
    sb::require_true(ieee::to_bits(mk::exp_ns::exp10_f64(input(-323.5))) == 1);
    sb::require_true(ieee::to_bits(mk::exp_ns::exp10_f32(input(-45.12f))) == 1);
    sb::require_true(ieee::to_bits(mk::pow_ns::pow(input(1e155), input(-2.0))) == 0x12688b70e62bULL);
    for ( int e = -1074; e < -1022; ++e ) sb::require_true(mk::log_ns::log2_f64(input(ieee::from_bits<f64>(u64(1) << (e + 1074)))) == e);
  }
  sb::end_test_case();

  sb::test_case("special values");
  const auto inf = ieee::inf_v<f64>(0);
  const auto nan = ieee::qnan_v<f64>();
  sb::require_true(ieee::is_nan(mk::pow_ns::pow(input(nan), input(f64(2)))));
  sb::require_true(ieee::is_nan(mk::pow_ns::pow(input(f64(2)), input(nan))));
  sb::require_true(ieee::to_bits(mk::exp_ns::exp_f32(input(100.f))) == 0x7f800000);
  sb::require_true(ieee::to_bits(mk::exp_ns::expm1_f32(input(100.f))) == 0x7f800000);
  sb::require_true(ieee::to_bits(mk::log_ns::log2_f32(input(0.f))) == 0xff800000);
  sb::require_true(ieee::to_bits(mk::log_ns::log1p_f32(input(-1.f))) == 0xff800000);
  sb::require_true(ieee::is_nan(mk::log_ns::log_f64(input(-1.0))));
  sb::require_true(ieee::is_nan(mk::hyp_ns::acosh_f64(input(0.9))));
  sb::require_true(ieee::is_nan(mk::hyp_ns::atanh_f64(input(1.1))));
  sb::require_true(ieee::is_nan(mk::exp_ns::exp_f64(input(nan))));
  sb::require_true(ieee::is_nan(mk::hyp_ns::sinh_f64(input(nan))));
  sb::require_true(ieee::to_bits(mk::hyp_ns::atanh_f64(input(-1.0))) == ieee::to_bits(-inf));
  sb::require_true(mk::hyp_ns::tanh_f64(input(-inf)) == -1.0);
  sb::require_true(ieee::to_bits(mk::hyp_ns::sinh_f64(input(0x1.633ce8fb9f87ep+9))) == ieee::to_bits(inf));
  sb::require_true(ieee::to_bits(mk::exp_ns::exp10_f64(input(0x1.34413509f79ffp+8))) == ieee::to_bits(inf));
  sb::require_true(ieee::to_bits(mk::log_ns::log1p_f64(input(-1.0))) == ieee::to_bits(-inf));
  sb::require_true(ieee::to_bits(mk::exp_ns::expm1_f64(input(-0.0))) == (u64(1) << 63));
  sb::require_true(ieee::to_bits(mk::hyp_ns::sinh_f32(input(-0.0f))) == (u32(1) << 31));
  sb::end_test_case();
  return 1;
}
