//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include <micron/array/carray.hpp>
#include <micron/array/mdarray.hpp>
#include <micron/io/console.hpp>
#include <micron/io/stdout.hpp>

namespace
{

constexpr usize elements = 1u << 26;

template<usize N, bool Assign>
[[gnu::noinline]] u64
copy_matrix()
{
  micron::mdarray<u32, 2> source(N / 16, 16), target;
  for ( usize i = 0; i < N; ++i ) source.data()[i] = i + 1;
  u64 sum = 0;
  for ( usize r = 0; r < elements / N; ++r ) {
    if constexpr ( Assign ) {
      target = source;
      asm volatile("" : : "r"(target.data()) : "memory");
      sum += target.data()[r % N];
    } else {
      micron::mdarray<u32, 2> copy(source);
      asm volatile("" : : "r"(copy.data()) : "memory");
      sum += copy.data()[r % N];
    }
  }
  constexpr u64 rounds = elements / N;
  constexpr u64 expected = (rounds / N) * N * (N + 1) / 2 + (rounds % N) * (rounds % N + 1) / 2;
  if ( sum != expected ) __builtin_trap();
  return sum;
}

template<typename T, usize N>
[[gnu::noinline]] u64
add_scalar()
{
  micron::carray<T, N> values;
  for ( usize r = 0; r < elements / N; ++r ) {
    values += T{ 1 };
    asm volatile("" : : "r"(values.data()) : "memory");
  }
  u64 sum = 0;
  for ( T value : values ) sum += static_cast<u64>(value);
  if ( sum != elements ) __builtin_trap();
  return sum;
}

struct workload {
  const char *name;
  u64 (*run)();
};

constexpr workload workloads[] = {
  { "copy_256", copy_matrix<256, false> },        { "copy_4096", copy_matrix<4096, false> },
  { "copy_65536", copy_matrix<65536, false> },    { "assign_4096", copy_matrix<4096, true> },
  { "assign_65536", copy_matrix<65536, true> },   { "add_f32_4096", add_scalar<float, 4096> },
  { "add_f32_65536", add_scalar<float, 65536> },  { "add_f64_4096", add_scalar<double, 4096> },
  { "add_f64_65536", add_scalar<double, 65536> },
};

}      // namespace

int
main(int argc, char **argv)
{
  bool found = false;
  for ( const workload &w : workloads ) {
    if ( argc > 1 && micron::strcmp(argv[1], w.name) != 0 ) continue;
    const u64 sum = w.run();
    micron::io::println(w.name, " elements=", elements, " checksum=", sum);
    found = true;
  }
  return found ? 0 : 1;
}
