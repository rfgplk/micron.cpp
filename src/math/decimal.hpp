//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../string/conversions/bits.hpp"
#include "../string/conversions/decimal.hpp"
#include "../string/conversions/decimal_simd.hpp"
#include "../types.hpp"
#include "bits/decimal_powers.hpp"
#include "ieee.hpp"

namespace micron::math
{

enum class decimal_error : u8 { none, nonfinite, short_output, internal_capacity, invalid_precision };

struct decimal_result {
  usize size = 0;
  decimal_error error = decimal_error::none;

  constexpr explicit
  operator bool() const noexcept
  {
    return error == decimal_error::none;
  }
};

struct fixed_decimal_options {
  u32 places = 0;
  i32 decimal_shift = 0;
  bool grouped = false;
  bool ties_away = false;
};

struct scientific_decimal_options {
  u32 places = 2;
  bool ties_away = false;
};

// Binary64 needs at most 767 exact significant digits
inline constexpr usize binary64_decimal_capacity = 800;

inline constexpr usize binary64_significant_decimal_capacity = 32;

namespace __impl
{

// At most ceil(767/9) limbs. Multiplication carries fit in u64 on every backend.
inline constexpr void
__binary64_digits(micron::__impl::__dec::__decimal &decimal, u64 mantissa, i32 exponent) noexcept
{
  if ( !mantissa ) return;
  if ( exponent < 0 ) {
    const i32 zeros = static_cast<i32>(__builtin_ctzll(mantissa));
    const i32 cancel = zeros < -exponent ? zeros : -exponent;
    mantissa >>= cancel;
    exponent += cancel;
  }
  u32 limbs[86];
  const u32 power = static_cast<u32>(exponent < 0 ? -exponent : exponent);
  const u32 row = exponent < 0 ? power / 13 : power / 29;
  const u16 *offsets = exponent < 0 ? __decimal_fives.offsets : __decimal_twos.offsets;
  const u32 *source = (exponent < 0 ? __decimal_fives.limbs : __decimal_twos.limbs) + offsets[row];
  u32 used = offsets[row + 1] - offsets[row];
  const u32 low = static_cast<u32>(mantissa % 1000000000), high = static_cast<u32>(mantissa / 1000000000);
  u64 carry = 0;
  for ( u32 i = 0; i < used; ++i ) {
    const u64 product = static_cast<u64>(source[i]) * low + (i ? static_cast<u64>(source[i - 1]) * high : 0) + carry;
    limbs[i] = static_cast<u32>(product % 1000000000);
    carry = product / 1000000000;
  }
  carry += static_cast<u64>(source[used - 1]) * high;
  while ( carry ) {
    limbs[used++] = static_cast<u32>(carry % 1000000000);
    carry /= 1000000000;
  }
  const auto multiply = [&](u32 factor) constexpr {
    u64 factor_carry = 0;
    for ( u32 i = 0; i < used; ++i ) {
      const u64 product = static_cast<u64>(limbs[i]) * factor + factor_carry;
      const u64 quotient = product / 1000000000;
      limbs[i] = static_cast<u32>(product - quotient * 1000000000);
      factor_carry = quotient;
    }
    while ( factor_carry ) {
      limbs[used++] = static_cast<u32>(factor_carry % 1000000000);
      factor_carry /= 1000000000;
    }
  };
  const i32 scale = exponent < 0 ? -exponent : 0;
  if ( exponent >= 0 ) {
    if ( power % 29 ) multiply(1u << (power % 29));
  } else {
    u32 remaining = power % 13;
    u32 factor = 1;
    while ( remaining-- ) factor *= 5;
    if ( factor != 1 ) multiply(factor);
  }
  u8 reversed[9];
  u32 top = limbs[used - 1], digits = 0;
  do {
    reversed[digits++] = static_cast<u8>(top % 10);
    top /= 10;
  } while ( top );
  decimal.ndigits = digits;
  for ( u32 i = 0; i < digits; ++i ) decimal.d[i] = reversed[digits - 1 - i];
  for ( u32 i = used - 1; i-- > 0; ) {
    decimal.d[decimal.ndigits++] = static_cast<u8>(limbs[i] / 100000000);
    micron::__impl::__digits::write8(decimal.d + decimal.ndigits, limbs[i] % 100000000);
    decimal.ndigits += 8;
  }
  decimal.point = static_cast<i32>(decimal.ndigits) - scale;
  micron::__impl::__dec::__dec_trim(decimal);
}

[[nodiscard]] inline constexpr decimal_error
unpack_binary64(f64 value, micron::__impl::__dec::__decimal &decimal, bool &negative) noexcept
{
  const u64 bits = ieee::to_bits(value);
  const u64 exponent = (bits >> 52) & 0x7ff;
  if ( exponent == 0x7ff ) return decimal_error::nonfinite;
  negative = (bits >> 63) != 0;
  u64 mantissa = bits & 0xfffffffffffffull;
  i32 binary_exponent = -1074;
  if ( exponent ) {
    mantissa |= u64{ 1 } << 52;
    binary_exponent = static_cast<i32>(exponent) - 1075;
  }
  __binary64_digits(decimal, mantissa, binary_exponent);
  return decimal.truncated ? decimal_error::internal_capacity : decimal_error::none;
}

inline constexpr void
round_digits(micron::__impl::__dec::__decimal &decimal, u32 keep, bool upward) noexcept
{
  decimal.ndigits = keep;
  if ( upward ) {
    u32 position = keep;
    while ( position && decimal.d[position - 1] == 9 ) decimal.d[--position] = 0;
    if ( position )
      ++decimal.d[position - 1];
    else {
      decimal.d[0] = 1;
      decimal.ndigits = 1;
      ++decimal.point;
    }
  }
  micron::__impl::__dec::__dec_trim(decimal);
}

template<bool Shortest = false>
[[nodiscard]] inline constexpr decimal_result
format(char *destination, usize capacity, f64 value, u32 significant_digits) noexcept
{
  micron::__impl::__dec::__decimal_t<Shortest ? 20 : binary64_decimal_capacity> decimal{};
  bool negative = false;
  if constexpr ( Shortest ) {
    // Ryu returns the nearest round-tripping significand directly. Keep
    // the same layout and atomic write as the exact decimal formatter.
    const u64 bits = ieee::to_bits(value);
    const u32 exponent = (bits >> 52) & 0x7ff;
    if ( exponent == 0x7ff ) return { 0, decimal_error::nonfinite };
    negative = bits >> 63;
    if ( bits << 1 ) {
      const auto digits = micron::__impl::__ryu::d2d(bits & 0xfffffffffffffull, exponent);
      micron::__impl::__dec::__dec_load_u64(decimal, digits.mantissa);
      decimal.point += digits.exponent;
    }
  } else {
    const auto unpacked = unpack_binary64(value, decimal, negative);
    if ( unpacked != decimal_error::none ) return { 0, unpacked };
    if ( significant_digits && significant_digits < decimal.ndigits )
      round_digits(decimal, significant_digits, micron::__impl::__dec::__dec_round_up(decimal, significant_digits));
  }

  char output[Shortest ? binary64_significant_decimal_capacity : binary64_decimal_capacity];
  usize size = 0;
  if ( negative ) output[size++] = '-';
  if ( !decimal.ndigits ) {
    output[size++] = '0';
  } else if ( decimal.point > 0 && decimal.point <= 16 && decimal.ndigits <= 32 ) {
    for ( i32 i = 0; i < decimal.point || i < static_cast<i32>(decimal.ndigits); ++i ) {
      if ( i == decimal.point ) output[size++] = '.';
      output[size++] = i < static_cast<i32>(decimal.ndigits) ? static_cast<char>('0' + decimal.d[i]) : '0';
    }
  } else if ( decimal.point <= 0 && decimal.point >= -6 && static_cast<i32>(decimal.ndigits) - decimal.point <= 32 ) {
    output[size++] = '0';
    output[size++] = '.';
    for ( i32 i = 0; i < -decimal.point; ++i ) output[size++] = '0';
    micron::__impl::__digits::ascii(output + size, decimal.d, decimal.ndigits);
    size += decimal.ndigits;
  } else {
    output[size++] = static_cast<char>('0' + decimal.d[0]);
    if ( decimal.ndigits > 1 ) {
      output[size++] = '.';
      micron::__impl::__digits::ascii(output + size, decimal.d + 1, decimal.ndigits - 1);
      size += decimal.ndigits - 1;
    }
    output[size++] = 'e';
    i32 scientific_exponent = decimal.point - 1;
    if ( scientific_exponent < 0 ) {
      output[size++] = '-';
      scientific_exponent = -scientific_exponent;
    }
    char digits[4]{};
    u32 count = 0;
    do {
      digits[count++] = static_cast<char>('0' + scientific_exponent % 10);
      scientific_exponent /= 10;
    } while ( scientific_exponent );
    while ( count ) output[size++] = digits[--count];
  }
  if ( !destination || size > capacity ) return { 0, decimal_error::short_output };
  if consteval {
    for ( usize i = 0; i < size; ++i ) destination[i] = output[i];
  } else {
    __builtin_memcpy(destination, output, size);
  }
  return { size };
}

[[nodiscard]] inline constexpr decimal_result
fixed(char *destination, usize capacity, micron::__impl::__dec::__decimal &decimal, bool negative, fixed_decimal_options options) noexcept
{
  if ( options.places > 18 || options.decimal_shift < -18 || options.decimal_shift > 18 ) return { 0, decimal_error::invalid_precision };
  if ( decimal.ndigits ) {
    decimal.point += options.decimal_shift;
    const i32 keep = decimal.point + static_cast<i32>(options.places);
    if ( keep < 0 )
      decimal.ndigits = 0;
    else if ( static_cast<u32>(keep) < decimal.ndigits ) {
      const bool up = options.ties_away ? decimal.d[keep] >= 5 : micron::__impl::__dec::__dec_round_up(decimal, static_cast<u32>(keep));
      round_digits(decimal, static_cast<u32>(keep), up);
    }
    if ( !decimal.ndigits ) decimal.point = 0;
  }
  const u32 whole = decimal.point > 0 ? static_cast<u32>(decimal.point) : 1;
  const usize groups = options.grouped ? (whole - 1) / 3 : 0;
  const usize length = usize(negative) + whole + groups + (options.places ? options.places + 1 : 0);
  if ( !destination || length > capacity ) return { 0, decimal_error::short_output };
  const auto digit
      = [&](i32 at) constexpr { return at >= 0 && static_cast<u32>(at) < decimal.ndigits ? static_cast<char>('0' + decimal.d[at]) : '0'; };
  usize out = 0;
  if ( negative ) destination[out++] = '-';
  for ( u32 i = 0; i < whole; ++i ) {
    if ( options.grouped && i && (whole - i) % 3 == 0 ) destination[out++] = ',';
    destination[out++] = digit(decimal.point - static_cast<i32>(whole - i));
  }
  if ( options.places ) destination[out++] = '.';
  for ( u32 i = 0; i < options.places; ++i ) destination[out++] = digit(decimal.point + static_cast<i32>(i));
  return { length };
}

// One digit before the point and a signed exponent with at least two
// digits. Round first, since a carry can change the exponent and its width.
[[nodiscard]] inline constexpr decimal_result
scientific(char *destination, usize capacity, micron::__impl::__dec::__decimal &decimal, bool negative,
           scientific_decimal_options options) noexcept
{
  if ( options.places > 18 ) return { 0, decimal_error::invalid_precision };
  const u32 keep = options.places + 1;
  if ( keep < decimal.ndigits ) {
    const bool up = options.ties_away ? decimal.d[keep] >= 5 : micron::__impl::__dec::__dec_round_up(decimal, keep);
    round_digits(decimal, keep, up);
  }
  const i32 power = decimal.ndigits ? decimal.point - 1 : 0;
  const auto magnitude = u32(power < 0 ? -power : power);
  const usize length = usize(negative) + keep + usize(options.places != 0) + 4 + usize(magnitude >= 100);
  if ( !destination || capacity < length ) return { 0, decimal_error::short_output };
  usize out = 0;
  if ( negative ) destination[out++] = '-';
  for ( u32 i = 0; i < keep; ++i ) {
    if ( i == 1 ) destination[out++] = '.';
    destination[out++] = i < decimal.ndigits ? char('0' + decimal.d[i]) : '0';
  }
  destination[out++] = 'E';
  destination[out++] = power < 0 ? '-' : '+';
  if ( magnitude >= 100 ) destination[out++] = char('0' + magnitude / 100);
  destination[out++] = char('0' + magnitude / 10 % 10);
  destination[out++] = char('0' + magnitude % 10);
  return { length };
}

};      // namespace __impl

// Exact finite value, preserving the existing spelling and atomic-output contract
[[nodiscard]] inline constexpr decimal_result
binary64_to_decimal(char *destination, usize capacity, f64 value) noexcept
{
  return __impl::format(destination, capacity, value, 0);
}

// Fewest significant digits preserving all finite binary64 bits, including
// negative zero. Preserve the fixed/scientific layout of binary64_to_decimal.
[[nodiscard]] inline constexpr decimal_result
binary64_to_shortest(char *destination, usize capacity, f64 value) noexcept
{
  return __impl::format<true>(destination, capacity, value, 0);
}

// Round to nearest significant decimal digits, with ties to even
[[nodiscard]] inline constexpr decimal_result
binary64_to_decimal(char *destination, usize capacity, f64 value, u32 significant_digits) noexcept
{
  if ( significant_digits < 1 || significant_digits > 17 ) return { 0, decimal_error::invalid_precision };
  return __impl::format(destination, capacity, value, significant_digits);
}

// Fixed decimal display with an optional decimal power shift, applied before
// rounding without first multiplying the binary64 input.
[[nodiscard]] inline constexpr decimal_result
binary64_to_fixed(char *destination, usize capacity, f64 value, fixed_decimal_options options) noexcept
{
  micron::__impl::__dec::__decimal decimal{};
  bool negative = false;
  const auto unpacked = __impl::unpack_binary64(value, decimal, negative);
  if ( unpacked != decimal_error::none ) return { 0, unpacked };
  return __impl::fixed(destination, capacity, decimal, negative, options);
}

[[nodiscard]] inline constexpr decimal_result
integer_to_fixed(char *destination, usize capacity, i64 value, fixed_decimal_options options) noexcept
{
  micron::__impl::__dec::__decimal decimal{};
  const bool negative = value < 0;
  micron::__impl::__dec::__dec_load_u64(decimal, negative ? u64{ 0 } - static_cast<u64>(value) : static_cast<u64>(value));
  return __impl::fixed(destination, capacity, decimal, negative, options);
}

template<class T>
  requires(micron::is_integral_v<T> && micron::is_unsigned_v<T> && sizeof(T) <= sizeof(u64))
[[nodiscard]] inline constexpr decimal_result
integer_to_fixed(char *destination, usize capacity, T value, fixed_decimal_options options) noexcept
{
  micron::__impl::__dec::__decimal decimal{};
  micron::__impl::__dec::__dec_load_u64(decimal, value);
  return __impl::fixed(destination, capacity, decimal, false, options);
}

[[nodiscard]] inline constexpr decimal_result
binary64_to_scientific(char *destination, usize capacity, f64 value, scientific_decimal_options options = {}) noexcept
{
  micron::__impl::__dec::__decimal decimal{};
  bool negative = false;
  const auto unpacked = __impl::unpack_binary64(value, decimal, negative);
  if ( unpacked != decimal_error::none ) return { 0, unpacked };
  return __impl::scientific(destination, capacity, decimal, negative, options);
}

template<class T>
  requires(micron::is_integral_v<T> && sizeof(T) <= sizeof(u64))
[[nodiscard]] inline constexpr decimal_result
integer_to_scientific(char *destination, usize capacity, T value, scientific_decimal_options options = {}) noexcept
{
  micron::__impl::__dec::__decimal decimal{};
  const bool negative = value < 0;
  micron::__impl::__dec::__dec_load_u64(decimal, negative ? u64{ 0 } - static_cast<u64>(value) : static_cast<u64>(value));
  return __impl::scientific(destination, capacity, decimal, negative, options);
}

namespace __impl
{
template<class C>
concept decimal_buffer = requires(C &out) {
  { out.begin() } -> micron::same_as<char *>;
  out.size();
};
}      // namespace __impl

template<__impl::decimal_buffer C>
[[nodiscard]] inline constexpr decimal_result
binary64_to_decimal(C &out, f64 value) noexcept
{
  return binary64_to_decimal(out.begin(), out.size(), value);
}

template<__impl::decimal_buffer C>
[[nodiscard]] inline constexpr decimal_result
binary64_to_decimal(C &out, f64 value, u32 significant_digits) noexcept
{
  return binary64_to_decimal(out.begin(), out.size(), value, significant_digits);
}

template<__impl::decimal_buffer C>
[[nodiscard]] inline constexpr decimal_result
binary64_to_shortest(C &out, f64 value) noexcept
{
  return binary64_to_shortest(out.begin(), out.size(), value);
}

template<__impl::decimal_buffer C>
[[nodiscard]] inline constexpr decimal_result
binary64_to_scientific(C &out, f64 value, scientific_decimal_options options = {}) noexcept
{
  return binary64_to_scientific(out.begin(), out.size(), value, options);
}

template<__impl::decimal_buffer C, class T>
  requires(micron::is_integral_v<T> && sizeof(T) <= sizeof(u64))
[[nodiscard]] inline constexpr decimal_result
integer_to_scientific(C &out, T value, scientific_decimal_options options = {}) noexcept
{
  return integer_to_scientific(out.begin(), out.size(), value, options);
}

template<__impl::decimal_buffer C>
[[nodiscard]] inline constexpr decimal_result
binary64_to_fixed(C &out, f64 value, fixed_decimal_options options) noexcept
{
  return binary64_to_fixed(out.begin(), out.size(), value, options);
}

template<__impl::decimal_buffer C, class T>
  requires(micron::is_integral_v<T> && sizeof(T) <= sizeof(u64))
[[nodiscard]] inline constexpr decimal_result
integer_to_fixed(C &out, T value, fixed_decimal_options options) noexcept
{
  return integer_to_fixed(out.begin(), out.size(), value, options);
}

};      // namespace micron::math
