//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/strings.hpp"
#include "../_float_parse.hpp"

namespace
{
namespace fmt = micron::format;
using view = micron::string_view<micron::string>;
constexpr usize rows = 16, length = 256;
alignas(64) char input[rows][length];

usize
consume(const micron::string &text)
{
  asm volatile("" : : "r"(text.data()) : "memory");
  return text.size() * 257 + text.data()[text.size() / 2];
}
}

int
main(int argc, char **argv)
{
  float_bench::suite bench(argc > 1 ? argv[1] : nullptr);
  for ( auto &row : input ) {
    for ( char &c : row ) c = static_cast<char>('a' + float_bench::random() % 26);
    for ( usize j = 0; j < length; j += 32 ) {
      row[j] = row[j + 1] = ':';
      row[j + 10] = '\t';
    }
    row[120] = '\0';
  }
  bench.measure("format_view_256", rows, 1024, [](usize i) { return consume(fmt::format("{}", view(input[i], length))); });
  bench.measure("format_prec_96", rows, 1024, [](usize i) { return consume(fmt::format("{:.96s}", view(input[i], length))); });
  bench.measure("remove_prefix", rows, 1024, [](usize i) { return consume(fmt::remove_prefix(view(input[i], length), "::")); });
  bench.measure("expandtabs", rows, 512, [](usize i) { return consume(fmt::expandtabs(view(input[i], length), 4)); });
  bench.measure("rsplit_limited", rows, 256, [](usize i) {
    auto parts = fmt::rsplit_to(view(input[i], length), "::", 2);
    return consume(parts[0]) + consume(parts[1]) + consume(parts[2]);
  });
  bench.measure("rsplit_all", rows, 128, [](usize i) {
    auto parts = fmt::rsplit_to(view(input[i], length), "::");
    usize sum = 0;
    for ( const auto &part : parts ) sum += consume(part);
    return sum;
  });
  return bench.matched ? 0 : 2;
}
