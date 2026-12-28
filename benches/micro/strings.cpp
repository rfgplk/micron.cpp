//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/string/string.hpp"
#include "../_float_parse.hpp"

namespace
{
constexpr usize length = 2048, rows = 16;
using stack_string = micron::sstring<length + 1>;
alignas(64) char input[rows][length];

void
prepare(usize stride)
{
  for ( usize i = 0; i < rows; ++i ) {
    for ( usize j = 0; j < length; ++j ) input[i][j] = static_cast<char>('a' + float_bench::random() % 26);
    for ( usize j = i % (stride - 1); j + 1 < length; j += stride ) input[i][j] = input[i][j + 1] = '/';
  }
}

template<class S, class Fn>
void
mutate(float_bench::suite &bench, const char *name, usize repeats, S &s, usize size, Fn op)
{
  bench.measure(name, rows, repeats, [&](usize i) {
    // NOTE: restore the input in retained storage before each mutation
    micron::memcpy(s.data(), input[i], size);
    s._buf_set_length(size);
    asm volatile("" ::: "memory");
    op(s);
    asm volatile("" : : "r"(s.data()) : "memory");
    const usize n = s.size();
    return n * 257 + s.data()[n / 2] + s.data()[n ? n - 1 : 0];
  });
}
}

int
main(int argc, char **argv)
{
  float_bench::suite bench(argc > 1 ? argv[1] : nullptr);
  micron::hstring<> heap(length + 1);
  stack_string stack;
  const auto remove = [](auto &s) { s.remove_all("//"); };
  const auto remove_byte = [](auto &s) { s.remove_all("/"); };
  const auto miss = [](auto &s) { s.remove_all("::"); };
  prepare(4);
  mutate(bench, "heap_remove_dense", 32, heap, length, remove);
  mutate(bench, "stack_remove_dense", 32, stack, length, remove);
  mutate(bench, "heap_remove_byte", 16, heap, length, remove_byte);
  mutate(bench, "stack_remove_byte", 16, stack, length, remove_byte);
  mutate(bench, "stack_replace_shrink", 32, stack, length, [](auto &s) { s.replace_all("//", "/"); });
  prepare(256);
  mutate(bench, "heap_remove_sparse", 512, heap, length, remove);
  mutate(bench, "stack_remove_sparse", 512, stack, length, remove);
  mutate(bench, "heap_remove_miss", 2048, heap, length, miss);
  mutate(bench, "stack_remove_miss", 2048, stack, length, miss);
  mutate(bench, "heap_multiply_512", 128, heap, 4, [](auto &s) { s *= 512; });
  mutate(bench, "stack_multiply_512", 128, stack, 4, [](auto &s) { s *= 512; });
  mutate(bench, "stack_repeat_512", 128, stack, 4, [](auto &s) { s.repeat(512); });
  mutate(bench, "heap_multiply_2", 2048, heap, 32, [](auto &s) { s *= 2; });
  mutate(bench, "stack_repeat_2", 8192, stack, 32, [](auto &s) { s.repeat(2); });

  stack_string corpus[rows];
  for ( usize i = 0; i < rows; ++i ) corpus[i].try_append(input[i], length);
  bench.measure("stack_find_miss", rows, 4096, [&](usize i) { return corpus[i].find("::") == micron::npos; });
  bench.measure("stack_rfind_miss", rows, 128, [&](usize i) { return corpus[i].rfind("::") == micron::npos; });
  bench.measure("stack_count_sparse", rows, 2048, [&](usize i) { return corpus[i].count("//"); });
  bench.measure("stack_find_set_miss", rows, 1024, [&](usize i) { return corpus[i].find_first_of(" .:") == micron::npos; });
  mutate(bench, "stack_reverse", 1024, stack, length, [](auto &s) { s.reverse(); });
  mutate(bench, "stack_upper", 1024, stack, length, [](auto &s) { s.to_upper(); });
  for ( auto &row : input ) {
    for ( usize j = 0; j < length / 4; ++j ) {
      row[j] = " \t\n\r"[j % 4];
      row[length - j - 1] = " \t\n\r"[j % 4];
    }
  }
  mutate(bench, "stack_trim", 512, stack, length, [](auto &s) { s.trim(); });
  return bench.matched ? 0 : 2;
}
