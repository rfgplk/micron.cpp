//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../_float_parse.hpp"

namespace
{
using namespace float_bench;
namespace digits = micron::__impl::__digits;
namespace pf = micron::__impl::__pf;
constexpr usize count = 1024;
alignas(64) char input[count][48];
u64 mant[count];
i64 exponent[count];

template<class F>
void
convert(suite &bench, const char *exact, const char *scaled, const char *product, const char *write, const char *halfway)
{
  constexpr bool wide = sizeof(F) == 8;
  for ( usize i = 0; i < count; ++i ) {
    mant[i] = 1 + random() % (wide ? 1000000000000ull : 1000000ull);
    exponent[i] = -1 - static_cast<i64>(random() % (wide ? 15 : 10));
  }
  auto clinger = [](usize i) {
    F out = 0;
    if ( !pf::__exact(mant[i], exponent[i], false, out) ) __builtin_trap();
    return bits(out);
  };
  if constexpr ( pf::__fpu_evaluates_narrow ) {
    bench.measure(exact, count, 256, clinger);
    for ( usize i = 0; i < count; ++i ) {
      mant[i] = 1 + random() % 100;
      exponent[i] = (wide ? 23 : 11) + random() % (wide ? 12 : 5);
    }
    bench.measure(scaled, count, 256, clinger);
  }
  for ( usize i = 0; i < count; ++i ) {
    mant[i] = 10000000000000000ull + random() % 90000000000000000ull;
    exponent[i] = static_cast<i64>(random() % (wide ? 600 : 70)) - (wide ? 316 : 51);
  }
  bench.measure(product, count, 256, [](usize i) {
    const auto a = pf::__eisel_lemire<F>(exponent[i], mant[i]);
    return a.mantissa + static_cast<u64>(a.power2);
  });
  F values[count];
  for ( usize i = 0; i < count; ++i ) values[i] = F(mant[i]) / F(1e14);
  bench.measure(write, count, 64, [&](usize i) {
    char text[26];
    const usize n = micron::to_chars(text, sizeof(text), values[i]);
    asm volatile("" : : "m"(text) : "memory");
    return n + static_cast<u64>(text[n - 1]);
  });
  const char *mid = wide ? "1.00000000000000011102230246251565404236316680908203125" : "1.000000059604644775390625";
  auto half = pf::__scan<true>(mid, mid + __builtin_strlen(mid));
  bench.measure(halfway, 1, 1024, [&](usize) { return bits(pf::__decimal_path<F>(half)); });
}
}      // namespace

int
main(int argc, char **argv)
{
  float_bench::suite bench(argc > 1 ? argv[1] : nullptr);
  auto token = [](usize i) { return input[i] + (i & 15); };
  for ( usize i = 0; i < count; ++i )
    for ( u32 j = 0; j < 20; ++j ) token(i)[j] = static_cast<char>('0' + float_bench::random() % 10);
  auto read8 = [&](usize i) {
    u32 group = 0;
    digits::read8(token(i), group);
    return group;
  };
  auto read16 = [&](usize i) {
    digits::__prefix16 group{};
    digits::read16(token(i), group);
    return group.mantissa + group.point;
  };
  bench.measure("digits8", count, 256, read8);
  bench.measure("digits16", count, 256, read16);
  for ( usize i = 0; i < count; ++i ) token(i)[1 + i % 3] = '.';
  bench.measure("point16", count, 256, read16);
  auto scan = [&](usize i) {
    const char *p = token(i);
    const auto s = pf::__scan<true>(p, p + 20);
    return s.mant + static_cast<u64>(s.exp10) + (s.stop - p);
  };
  auto parse = [&](usize i) { return float_bench::bits(micron::format::to_double(token(i), 20)); };
  for ( usize i = 0; i < count; ++i ) token(i)[18] = ',';
  bench.measure("scan_long", count, 128, scan);
  bench.measure("parse_long", count, 128, parse);
  for ( usize i = 0; i < count; ++i ) token(i)[5 + float_bench::random() % 6] = ',';
  bench.measure("scan_short", count, 128, scan);
  bench.measure("parse_short", count, 128, parse);
  convert<f64>(bench, "clinger64", "scale64", "eisel64", "write64", "decimal64");
  convert<f32>(bench, "clinger32", "scale32", "eisel32", "write32", "decimal32");
  return bench.matched ? 0 : 2;
}
