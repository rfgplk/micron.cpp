// math_activation.cpp
// Snowball tests for math::activation — relu/leaky_relu/elu/gelu/silu/mish/...

#include "../../src/math/activation.hpp"
#include "../../src/std.hpp"
#include "../../src/vector/vector.hpp"

#include "../snowball/snowball.hpp"

using sb::end_test_case;
using sb::print;
using sb::require_true;
using sb::test_case;

using namespace micron;
using namespace micron::math;

static bool
near(f64 a, f64 b, f64 eps = 1e-7)
{
  f64 d = a - b;
  return (d < 0 ? -d : d) < eps;
}

template<typename F>
static void
check_gelu()
{
  constexpr F inv_sqrt2 = F(0.707106781186547524400844362104849039L);
  const F edges[]{
    -F(0), F(0),  F(0.125),          F(-0.25),          F(0.5),           F(-0.75), F(1), F(-1.18), F(-10), F(6), F(8), F(9), F(-40), F(40),
    F(2),  F(-2), ieee::inf_v<F>(0), ieee::inf_v<F>(1), ieee::qnan_v<F>()
  };
  alignas(32) F input[268], copy[268], output[268];
  for ( usize pattern = 0; pattern < 3; ++pattern )
    for ( usize offset = 0; offset < 4; ++offset )
      for ( usize n : { 0u, 1u, 2u, 3u, 4u, 7u, 8u, 15u, 31u, 32u, 33u, 63u, 128u, 257u } ) {
        F *data = input + 1 + offset, *in_place = copy + 1 + offset, *out = output + 4 - offset;
        out[-1] = out[n] = in_place[-1] = in_place[n] = F(91);
        for ( usize i = 0; i < n; ++i ) {
          const F x = pattern == 0   ? edges[i % (sizeof(edges) / sizeof(F))]
                      : pattern == 1 ? F(int(i % 251) - 125) / F(106)
                                     : F(int(i) - 128) / F(13);
          data[i] = in_place[i] = x;
        }
        activation::gelu<F>(data, out, n);
        activation::gelu<F>(in_place, n);
        require_true(out[-1] == 91 && out[n] == 91 && in_place[-1] == 91 && in_place[n] == 91);
        for ( usize i = 0; i < n; ++i ) {
          const F x = data[i];
          const F expected = x > 40 ? x : x < -40 ? -F(0) : F(0.5) * x * mk::special::erfc<F>(-x * inv_sqrt2);
          if ( ieee::is_nan(expected) )
            require_true(ieee::is_nan(out[i]) && ieee::is_nan(in_place[i]));
          else {
            require_true(ieee::to_bits(out[i]) == ieee::to_bits(in_place[i]));
            require_true(ieee::to_bits(out[i]) == ieee::to_bits(expected));
          }
        }
      }
}

int
main()
{
  print("=== ACTIVATION TESTS ===");

  test_case("GELU packets, repeated bit patterns and distinct tails preserve scalar rounding in either layout");
  check_gelu<f32>();
  check_gelu<f64>();
  end_test_case();

  test_case("relu / leaky_relu");
  {
    require_true(near(activation::relu<f64>(0.0), 0.0));
    require_true(near(activation::relu<f64>(2.0), 2.0));
    require_true(near(activation::relu<f64>(-2.0), 0.0));

    require_true(near(activation::leaky_relu<f64>(2.0), 2.0));
    require_true(near(activation::leaky_relu<f64>(-2.0, 0.1), -0.2));
  }
  end_test_case();

  test_case("elu");
  {
    require_true(near(activation::elu<f64>(2.0, 1.0), 2.0));
    require_true(near(activation::elu<f64>(0.0, 1.0), 0.0));
    require_true(near(activation::elu<f64>(-2.0, 1.0), -0.8646647167633873, 1e-9));
  }
  end_test_case();

  test_case("gelu / gelu_approx");
  {
    require_true(near(activation::gelu<f64>(0.0), 0.0));
    // gelu(1) ≈ 0.8413447460685429 (via erf — faithful ~5 ulp)
    require_true(near(activation::gelu<f64>(1.0), 0.8413447460685429, 1e-6));
    // approximation should be close but not bit-equal
    require_true(near(activation::gelu_approx<f64>(1.0), 0.8413447460685429, 1e-3));
    const f64 tail = activation::gelu<f64>(-10.0);
    require_true(tail < -7.61985e-23 && tail > -7.61986e-23);
    const f64 approximate_tail = activation::gelu_approx<f64>(-10.0);
    require_true(approximate_tail < -1e-38 && approximate_tail > -2e-37);
    constexpr f64 largest = 0x1.fffffffffffffp1023;
    constexpr f64 points[]{ 0.25, 1.0, 4.0, 8.0, 20.0, 65.0, largest };
    for ( const f64 x : points ) {
      require_true(near(activation::gelu<f64>(x) - activation::gelu<f64>(-x), x, 2e-14));
      require_true(near(activation::gelu_approx<f64>(x) - activation::gelu_approx<f64>(-x), x, 2e-14));
    }
  }
  end_test_case();

  test_case("silu / mish / softsign / hardswish");
  {
    // silu(0) = 0
    require_true(near(activation::silu<f64>(0.0), 0.0));
    // silu(2) = 2 · σ(2) ≈ 2 · 0.880797 = 1.761594
    require_true(near(activation::silu<f64>(2.0), 1.7615941559557649, 1e-7));

    require_true(near(activation::mish<f64>(0.0), 0.0));

    require_true(near(activation::softsign<f64>(2.0), 2.0 / 3.0, 1e-12));
    require_true(near(activation::softsign<f64>(-3.0), -3.0 / 4.0, 1e-12));

    require_true(near(activation::hardswish<f64>(-3.0), 0.0));
    require_true(near(activation::hardswish<f64>(3.0), 3.0));
    require_true(near(activation::hardswish<f64>(0.0), 0.0));
  }
  end_test_case();

  test_case("bulk + container");
  {
    f64 x[4] = { -1, 0, 1, 2 };
    activation::relu<f64>(x, 4);
    require_true(near(x[0], 0.0));
    require_true(near(x[1], 0.0));
    require_true(near(x[2], 1.0));
    require_true(near(x[3], 2.0));

    micron::vector<f64> v(3, 0.0);
    v[0] = -1;
    v[1] = 0;
    v[2] = 1;
    activation::silu(v);
    require_true(near(v[0], -0.2689414213699951, 1e-7));
    require_true(near(v[1], 0.0));
    require_true(near(v[2], 0.7310585786300049, 1e-7));
  }
  end_test_case();

  test_case("parameterized activation containers guard short outputs and handle exact aliasing");
  {
    for ( const bool exponential : { false, true } )
      for ( usize size : { 0, 1, 3, 8, 17, 256, 257 } ) {
        micron::vector<f64> samples(size, -1.0), destination(size + 1, 19.0);
        const auto &source = samples;
        const auto apply = [&](auto &out) {
          if ( exponential )
            activation::elu(source, out, .5);
          else
            activation::leaky_relu(source, out, .5);
        };
        if ( size ) {
          micron::vector<f64> short_output(size - 1, 19.0);
          apply(short_output);
          for ( usize i = 0; i + 1 < size; ++i ) require_true(short_output[i] == 19);
        }
        apply(destination);
        require_true(destination[size] == 19);
        for ( usize i = 0; i < size; ++i ) {
          require_true(source[i] == -1);
          require_true(near(destination[i], exponential ? -.31606027941427883 : -.5, 1e-12));
        }
        apply(samples);
        for ( usize i = 0; i < size; ++i ) require_true(samples[i] == destination[i]);
      }
  }
  end_test_case();

  print("=== activation ok ===");
  return 1;
}
