//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../support/exact_decimal.hpp"
#include <micron/memory/mman.hpp>
#include <micron/string/format.hpp>
#include <micron/string/unistring.hpp>
#include <snowball/snowball.hpp>

namespace
{
namespace pf = micron::__impl::__pf;

template<typename F> using UInt = typename micron::math::ieee::traits<F>::uint_type;

template<typename F>
constexpr bool
check(const char *text, usize n, UInt<F> bits, bool success)
{
  F v{};
  const bool ok = micron::from_chars(v, text, n);
  return ok == success && micron::math::ieee::to_bits(v) == bits;
}

template<typename F, usize N>
constexpr bool
literal(const char (&text)[N], UInt<F> bits, bool success = true)
{
  return check<F>(text, N - 1, bits, success);
}

static_assert(literal<f64>("0x1.8p-1075", 1));
static_assert(literal<f32>("-0x1.8p-150", 0x80000001u));
static_assert(literal<f32>("0x1p-150", 0, false));
static_assert(literal<f64>("0x1p-1076", 0, false));
static_assert(literal<f64>("0x1.00000000000000001p-1075", 1));
static_assert(literal<f64>("45035996273704965e-1", 0x4330000000000000ull));
static_assert(literal<f32>("12800002288818359375e-17", 0x43000002u));

static_assert(micron::read_decimal_digits8("123456789", 9).value == 12345678);
static_assert(micron::read_decimal_digits8("987e0", 5).count == 3);

u64 seed = 0xc481a978d97bf243ull;

u64
next()
{
  seed ^= seed << 13;
  seed ^= seed >> 7;
  seed ^= seed << 17;
  return seed;
}

// NOTE: expand the exact midpoint between adjacent binary values in base ten
template<typename F>
void
midpoint(UInt<F> lower)
{
  using T = micron::math::ieee::traits<F>;
  constexpr i32 mb = T::mant_bits;
  const i32 field = static_cast<i32>(lower >> mb);
  const u64 mant = (lower & T::mant_mask) | (field ? u64{ 1 } << mb : 0);
  const i32 exponent = (field ? field : 1) - (sizeof(F) == 8 ? 1023 : 127) - mb;
  char text[1200];
  u32 n, scale;
  mtest::exact_decimal::expand(2 * mant + 1, exponent - 1, text, n, scale);
  const u32 last = n - 1;
  text[n++] = 'e';
  text[n++] = '-';
  for ( u32 factor = 1000; factor; factor /= 10 ) text[n++] = static_cast<char>('0' + scale / factor % 10);
  const char digit = text[last];
  for ( i32 delta = -1; delta <= 1; ++delta ) {
    if ( (delta < 0 && digit == '0') || (delta > 0 && digit == '9') ) continue;
    text[last] = static_cast<char>(digit + delta);
    const UInt<F> expected = lower + (delta > 0 || (delta == 0 && (lower & 1)));
    sb::require_true(check<F>(text, n, expected, expected != 0 && expected != T::exp_mask));
  }
}

template<typename F>
void
boundaries()
{
  using T = micron::math::ieee::traits<F>;
  midpoint<F>(0);
  midpoint<F>(1);
  midpoint<F>(T::mant_mask);
  midpoint<F>(T::exp_mask - 1);
  for ( UInt<F> field = 1; field < (T::exp_mask >> T::mant_bits); ++field )
    midpoint<F>(static_cast<UInt<F>>((field << T::mant_bits) | (next() & T::mant_mask)));
}

template<class F>
void
compare(const char *p, const char *end, const char *oracle)
{
  F bounded{}, scalar{};
  const char *a, *b;
  const auto status = pf::__parse<F, true>(p, end, bounded, a);
  const auto reference = pf::__parse<F, false>(oracle, static_cast<const char *>(nullptr), scalar, b);
  sb::require_true(status == reference);
  sb::require(a - p, b - oracle);
  sb::require(micron::math::ieee::to_bits(bounded), micron::math::ieee::to_bits(scalar));
}

template<class F>
void
strides(const F (&values)[4])
{
  char storage[4 * 32 + 2];
  for ( usize stride = 0; stride <= 32; ++stride ) {
    for ( auto &c : storage ) c = '#';
    const auto lengths = micron::to_chars4(storage + 1, stride, values);
    for ( usize i = 0; i < 4; ++i ) {
      char text[32];
      const usize n = micron::to_chars(text, stride, values[i]);
      sb::require(lengths[i], n);
      for ( usize j = 0; j < stride; ++j ) sb::require(storage[1 + stride * i + j], j < n ? text[j] : '#');
    }
    sb::require(storage[0], '#');
    sb::require(storage[1 + 4 * stride], '#');
  }
  sb::require(micron::to_chars4(nullptr, 32, values)[0], usize{ 0 });
  sb::require(micron::to_chars4(storage, ~usize{ 0 }, values)[3], usize{ 0 });
}
}

int
main()
{
  sb::test_case("ties and their decimal neighbours across all binary exponents");
  boundaries<f32>();
  boundaries<f64>();
  sb::end_test_case();

  sb::test_case("bounded tokens at both page edges agree with the scalar scanner");
  constexpr usize page = 65536;
  auto *base
      = reinterpret_cast<char *>(micron::mmap(nullptr, 3 * page, micron::prot_none, micron::map_private | micron::map_anonymous, -1, 0));
  sb::require_true(!micron::mmap_failed(base));
  sb::require(micron::mprotect(base + page, page, micron::prot_read | micron::prot_write), 0);
  for ( usize size = 0; size <= 9; ++size ) {
    char *p = base + 2 * page - size;
    for ( usize lane = 0; lane < 8; ++lane ) {
      for ( u32 octet = 0; octet <= 255; ++octet ) {
        for ( usize j = 0; j < size; ++j ) p[j] = static_cast<char>(j == lane ? octet : '0' + next() % 10);
        u32 value = 0, count = 0;
        while ( count < size && count < 8 && p[count] >= '0' && p[count] <= '9' ) value = value * 10 + static_cast<u32>(p[count++] - '0');
        const auto digits = micron::read_decimal_digits8(p, size);
        sb::require(digits.count, count);
        sb::require(digits.value, value);
      }
    }
  }
  char oracle[98];
  constexpr char separators[] = ".,eE+-\t X";
  for ( usize n = 0; n <= 96; ++n ) {
    for ( u32 trial = 0; trial < 256; ++trial ) {
      for ( usize i = 0; i < n; ++i ) oracle[i] = static_cast<char>('0' + next() % 10);
      if ( n && (trial & 1) ) oracle[0] = '-';
      if ( n >= 3 ) oracle[1 + next() % (n - 1)] = '.';
      if ( n && trial % 3 ) oracle[next() % n] = static_cast<char>(trial);
      if ( n && trial % 5 == 0 ) oracle[next() % n] = separators[next() % sizeof(separators)];
      oracle[n] = 0;
      for ( char *p : { base + page, base + 2 * page - n } ) {
        for ( usize i = 0; i < n; ++i ) p[i] = oracle[i];
        compare<f32>(p, p + n, oracle);
        compare<f64>(p, p + n, oracle);
      }
    }
  }
  sb::require(micron::munmap(reinterpret_cast<addr_t *>(base), page * 3), 0);
  sb::end_test_case();

  sb::test_case("wide strings use whole code units");
  f64 value{};
  sb::require_false(micron::try_parse_double(u"\u0169nf", 3, value));

  struct wide_token {
    const char16_t *
    cdata() const
    {
      return u"12.5";
    }

    usize
    size() const
    {
      return 4;
    }
  } sample;

  sb::require_true(micron::format::parse_double(sample).cast<f64>() == 12.5);
  sb::require_true(micron::format::to_float(sample) == 12.5f);
  sb::end_test_case();

  sb::test_case("bounded writers respect each stride and reject excessive precision");
  strides<f32>({ 1, -0.5f, 1.23456789f, 1e-36f });
  strides<f64>({ 1, -0.5, 1.234567890123456, 1e-300 });
  for ( auto fmt :
        { micron::float_format::fixed, micron::float_format::scientific, micron::float_format::general, micron::float_format::hex } ) {
    char text[12]{};
    sb::require(micron::to_chars(text, sizeof(text), 100.5, fmt, 2147483647), usize{ 0 });
    for ( auto c : text ) sb::require(c, char{});
  }
  char out[8]{};
  sb::require(micron::__impl::__fpconv::d2e_buffered(0.5, out, sizeof(out), ~u32{ 0 }), usize{ 0 });
  sb::require(micron::__impl::__fpconv::d2f_buffered(0.0, out, sizeof(out), ~u32{ 0 }), usize{ 0 });
  const auto shortest = micron::float_to_string_stack(0.1f);
  sb::require(shortest.size(), micron::to_chars(out, sizeof(out), f32(0.1f)));
  sb::require(micron::to_general_stack(micron::math::ieee::inf_v<f64>(false)).size(), usize{ 3 });
  sb::end_test_case();
  return 1;
}
