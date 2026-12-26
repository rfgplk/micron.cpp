//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include <micron/io/console.hpp>
#include <micron/io/stdout.hpp>
#include <micron/vector/convector.hpp>
#include <micron/vector/fvector.hpp>
#include <micron/vector/segmented_vector.hpp>

namespace
{

constexpr usize count = 1024;
constexpr usize rounds = 16384;

template<class V>
[[gnu::noinline]] u64
compact(usize stride)
{
  V values(count);
  u32 input[count];
  usize retained = 0;
  for ( usize i = 0; i < count; ++i ) {
    input[i] = (i + 1) % stride ? i + 1 : 0;
    retained += input[i] != 0;
  }

  u64 total = 0;
  for ( usize r = 0; r < rounds; ++r ) {
    values.set_size(count);
    micron::memcpy(values.data(), input, count);
    values.remove(u32{ 0 });
    asm volatile("" : : "r"(values.data()) : "memory");
    total += values.size();
  }
  if ( total != retained * rounds ) __builtin_trap();
  usize pos = 0;
  for ( const auto v : input )
    if ( v && values[pos++] != v ) __builtin_trap();
  return total;
}

template<usize Chunk>
[[gnu::noinline]] u64
grow(usize step)
{
  micron::segmented_vector<u32, Chunk> values;
  if ( !values.try_resize(count) ) __builtin_trap();
  u64 total = 0;
  for ( usize r = 0; r < rounds; ++r ) {
    values.clear();
    for ( usize n = step; n <= count; n += step )
      if ( !values.try_resize(n) ) __builtin_trap();
    asm volatile("" : : "r"(&values) : "memory");
    const usize index = r % count;
    if ( values[index] ) __builtin_trap();
    values[index] = r + 1;
    total += values.size();
  }
  if ( total != count * rounds ) __builtin_trap();
  return total;
}

struct workload {
  const char *name;
  u64 (*run)(usize);
  usize arg;
};

constexpr workload workloads[] = {
  { "vector_miss", compact<micron::vector<u32>>, count + 1 },
  { "vector_last", compact<micron::vector<u32>>, count },
  { "vector_sparse", compact<micron::vector<u32>>, 32 },
  { "vector_half", compact<micron::vector<u32>>, 2 },
  { "vector_all", compact<micron::vector<u32>>, 1 },
  { "fvector_sparse", compact<micron::fvector<u32>>, 32 },
  { "convector_sparse", compact<micron::convector<u32>>, 32 },
  { "segmented_256", grow<256>, count },
  { "segmented_16", grow<16>, count },
  { "segmented_single", grow<256>, 1 },
};

}      // namespace

int
main(int argc, char **argv)
{
  bool found = false;
  for ( const auto &w : workloads ) {
    if ( argc > 1 && micron::strcmp(argv[1], w.name) != 0 ) continue;
    const u64 result = w.run(w.arg);
    micron::io::println(w.name, " items=", count * rounds, " checksum=", result);
    found = true;
  }
  return found ? 0 : 1;
}
