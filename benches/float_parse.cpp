//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "_float_parse.hpp"

namespace
{
using namespace float_bench;
constexpr usize count = 4096;
char data[count * 48];
u32 offsets[count + 1];

void
generate(u32 min_fraction, u32 max_fraction, bool exponent)
{
  u32 pos = 0;
  for ( u32 i = 0; i < count; ++i ) {
    offsets[i] = pos;
    if ( random() & 1 ) data[pos++] = '-';
    const u32 integer = 1 + static_cast<u32>(random() % 3);
    data[pos++] = static_cast<char>('0' + (integer == 1 ? random() % 10 : 1 + random() % 9));
    for ( u32 j = 1; j < integer; ++j ) data[pos++] = static_cast<char>('0' + random() % 10);
    data[pos++] = '.';
    const u32 fraction = min_fraction + static_cast<u32>(random() % (max_fraction - min_fraction + 1));
    for ( u32 j = 0; j < fraction; ++j ) data[pos++] = static_cast<char>('0' + random() % 10);
    if ( exponent ) {
      data[pos++] = 'e';
      data[pos++] = random() & 1 ? '-' : '+';
      data[pos++] = static_cast<char>('0' + random() % 3);
      data[pos++] = static_cast<char>('0' + random() % 10);
    }
    data[pos++] = ',';
  }
  offsets[count] = pos;
}

template<typename F>
void
workload(suite &bench, const char *strict, const char *prefix)
{
  bench.measure(strict, count, 32, [](usize i) {
    F v;
    if ( !micron::from_chars(v, data + offsets[i], offsets[i + 1] - offsets[i] - 1) ) __builtin_trap();
    return bits(v);
  });
  bench.measure(prefix, count, 32, [](usize i) {
    const char *p = data + offsets[i];
    const usize left = offsets[count] - offsets[i];
    if constexpr ( sizeof(F) == 8 )
      return bits(micron::format::to_double(p, left));
    else
      return bits(micron::format::to_float(p, left));
  });
}
}

int
main(int argc, char **argv)
{
  float_bench::suite bench(argc > 1 ? argv[1] : nullptr);
  generate(1, 7, false);
  workload<f64>(bench, "short64", "prefix_short64");
  workload<f32>(bench, "short32", "prefix_short32");
  generate(14, 16, false);
  workload<f64>(bench, "long64", "prefix_long64");
  workload<f32>(bench, "long32", "prefix_long32");
  generate(1, 17, false);
  workload<f64>(bench, "mixed64", "prefix_mixed64");
  workload<f32>(bench, "mixed32", "prefix_mixed32");
  generate(3, 17, true);
  workload<f64>(bench, "exp64", "prefix_exp64");
  workload<f32>(bench, "exp32", "prefix_exp32");
  generate(23, 33, false);
  workload<f64>(bench, "tail64", "prefix_tail64");
  workload<f32>(bench, "tail32", "prefix_tail32");
  return bench.matched ? 0 : 2;
}
