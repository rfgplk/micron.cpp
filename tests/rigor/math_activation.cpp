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

int
main()
{
  print("=== ACTIVATION TESTS ===");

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
