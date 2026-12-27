//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../support/exact_decimal.hpp"
#include <micron/string/format.hpp>
#include <micron/string/unistring.hpp>
#include <snowball/snowball.hpp>

namespace
{
using fmt = micron::float_format;

template<class F>
void
expect(F value, fmt format, i32 precision, const char *want, usize size)
{
  char storage[1204];
  for ( usize cap : { size - 1, size, size + 1 } ) {
    for ( usize i = 0; i < size + 3; ++i ) storage[i] = '#';
    const usize n = micron::to_chars(storage + 1, cap, value, format, precision);
    sb::require(n, cap >= size ? size : usize{ 0 });
    sb::require(storage[0], '#');
    for ( usize i = 0; i < size + 2; ++i ) sb::require(storage[i + 1], i < n ? want[i] : '#');
  }
}

template<class F, usize N>
void
expect(F value, fmt format, i32 precision, const char (&want)[N])
{
  expect(value, format, precision, want, N - 1);
}

template<class F>
void
oracle(F value, u32 precision)
{
  using T = micron::math::ieee::traits<F>;
  const auto bits = micron::math::ieee::to_bits(value);
  const bool neg = (bits & T::sign_mask) != 0;
  const i32 field = static_cast<i32>((bits & T::exp_mask) >> T::mant_bits);
  const u64 mant = (bits & T::mant_mask) | (field ? u64{ 1 } << T::mant_bits : 0);
  const i32 exponent = (field ? field : 1) - (sizeof(F) == 8 ? 1023 : 127) - T::mant_bits;
  char want[1200];
  const auto nf = mtest::exact_decimal::fixed(mant, exponent, neg, precision, want);
  expect(value, fmt::fixed, static_cast<i32>(precision), want, nf);
  const auto ne = mtest::exact_decimal::sci(mant, exponent, neg, precision, want);
  expect(value, fmt::scientific, static_cast<i32>(precision), want, ne);
}

template<class F>
void
ties()
{
  using T = micron::math::ieee::traits<F>;
  using U = typename T::uint_type;
  // NOTE: odd multiples of the next binary fraction are decimal midpoints
  for ( u32 precision = 0; precision <= 20; ++precision ) {
    for ( u32 m = 1; m < 64; m += 2 ) {
      const auto mid = micron::math::ieee::to_bits(F(m) / F(2u << precision));
      for ( U bits = mid - 1; bits <= mid + 1; ++bits ) {
        oracle(__builtin_bit_cast(F, bits), precision);
        oracle(__builtin_bit_cast(F, U(bits | T::sign_mask)), precision);
      }
    }
  }
  for ( U bits :
        { U(0), U(1), U(2), U(T::mant_mask - 1), U(T::mant_mask), U(T::mant_mask + 1), U(T::mant_mask + 2), U(T::exp_mask - 1) } ) {
    for ( u32 precision : { 0u, 1u, 6u, 9u, 17u, 18u, 19u, 20u, 32u, 100u } ) {
      oracle(__builtin_bit_cast(F, bits), precision);
      oracle(__builtin_bit_cast(F, U(bits | T::sign_mask)), precision);
    }
  }
}

template<class F>
void
shortest()
{
  using T = micron::math::ieee::traits<F>;
  using U = typename T::uint_type;
  for ( U exp = 0; exp < (T::exp_mask >> T::mant_bits); ++exp ) {
    for ( U mant : { U(0), U(1), U(T::mant_mask - 1), U(T::mant_mask) } ) {
      const U raw = U((exp << T::mant_bits) | mant);
      for ( U bits : { raw, U(raw | T::sign_mask) } ) {
        const F value = __builtin_bit_cast(F, bits);
        char text[26];
        const usize n = micron::to_chars(text, sizeof(text), value);
        sb::require_true(n && n <= sizeof(text));
        F back{};
        sb::require_true(micron::from_chars(back, text, n));
        sb::require(micron::math::ieee::to_bits(back), bits);
      }
    }
  }
}
}

int
main()
{
  sb::test_case("decimal midpoint neighbours and exponent boundaries");
  ties<f32>();
  ties<f64>();
  oracle(__builtin_bit_cast(f64, u64{ 1 }), 1074);
  oracle(__builtin_bit_cast(f32, u32{ 1 }), 149);
  sb::end_test_case();

  sb::test_case("single precision subnormals survive promotion with input flushing enabled");
  volatile u32 least = 1;
  const f32 tiny = __builtin_bit_cast(f32, u32(least));
  expect(tiny, fmt::scientific, 8, "1.40129846e-45");
  expect(tiny, fmt::hex, -1, "0x1p-149");
  expect(tiny, fmt::general, 3, "1.4e-45");
  const auto heap = micron::float_to_string(tiny, 45);
  const auto stack = micron::float_to_string_stack<64>(tiny, 45);
  const auto generic = micron::to_string_stack<64>(tiny, 45);
  const auto fixed = micron::format::precision(tiny, 45);
  sb::require_true(heap.size() == 47 && heap[46] == '1');
  sb::require_true(stack.size() == 47 && stack[46] == '1');
  sb::require_true(generic.size() == 47 && generic[46] == '1');
  sb::require_true(fixed.size() == 47 && fixed[46] == '1');
  sb::end_test_case();

  sb::test_case("rounding changes the exponent before general format selection");
  expect(2.5, fmt::fixed, 0, "2");
  expect(-3.5f, fmt::fixed, 0, "-4");
  expect(-0.5, fmt::fixed, 0, "-0");
  expect(-0.0, fmt::scientific, 2, "-0.00e+00");
  expect(9.999, fmt::scientific, 2, "1.00e+01");
  expect(999.5, fmt::general, 3, "1e+03");
  expect(998.5, fmt::general, 3, "998");
  expect(0.000099999, fmt::general, 3, "0.0001");
  expect(-0.0000999, fmt::general, 3, "-9.99e-05");
  expect(0.0f, fmt::general, 0, "0");
  expect(-0.0f, fmt::general, 0, "-0");
  expect(0x1.fffffffffffffp1023, fmt::scientific, 16, "1.7976931348623157e+308");
  expect(0x1p-1074, fmt::scientific, 16, "4.9406564584124654e-324");
  expect(micron::math::ieee::inf_v<f64>(), fmt::general, 6, "Inf");
  expect(micron::math::ieee::inf_v<f64>(1), fmt::fixed, 2, "-Inf");
  expect(micron::math::ieee::qnan_v<f64>(), fmt::scientific, 2, "NaN");
  sb::end_test_case();

  sb::test_case("hexadecimal ties use the last retained nibble");
  expect(-0.0, fmt::hex, -1, "-0x0p+0");
  expect(0x1.28p0, fmt::hex, 1, "0x1.2p+0");
  expect(0x1.38p0, fmt::hex, 1, "0x1.4p+0");
  expect(0x1.2800000000001p0, fmt::hex, 1, "0x1.3p+0");
  expect(0x1.ff8p9, fmt::hex, 2, "0x2.00p+9");
  expect(0x1.8p0, fmt::hex, 0, "0x2p+0");
  expect(0x1p-1074, fmt::hex, -1, "0x0.0000000000001p-1022");
  expect(0x0.fffffffffffffp-1022, fmt::hex, 0, "0x1p-1022");
  expect(micron::math::ieee::inf_v<f64>(), fmt::hex, -1, "Inf");
  sb::end_test_case();

  sb::test_case("shortest strings recover both signs across every exponent");
  shortest<f32>();
  shortest<f64>();
  sb::end_test_case();
  return 1;
}
