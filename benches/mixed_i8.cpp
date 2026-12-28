// Copyright (c) 2026 David Lucius Severus
// Distributed under the Boost Software License, Version 1.0.
#include <micron/chrono/clock.hpp>
#include <micron/io/console.hpp>
#include <micron/math/blas/mixed.hpp>
#include <micron/vector/vector.hpp>

namespace
{
using micron::chrono::mono_ns;
namespace mx = micron::math::blas::mixed;

bool
run(usize rows, usize channels, usize width, i32 zero)
{
  micron::vector<i8, micron::allocator_serial<>, false> x(rows * width), w(channels * width);
  micron::vector<i32, micron::allocator_serial<>, false> result(rows * channels);
  for ( usize i = 0; i < x.size(); ++i ) x[i] = static_cast<i8>(i * 13 + i / 7);
  for ( usize i = 0; i < w.size(); ++i ) w[i] = static_cast<i8>(i * 43 + i / 3);
  auto product = [&]() {
    return mx::gemm_i8_row(false, true, rows, channels, width, x.data(), width, zero, w.data(), width, 0, result.data(), channels)
           == mx::status::ok;
  };
  if ( !product() ) return false;
  i64 checksum{};
  for ( usize i = 0; i < rows; ++i )
    for ( usize j = 0; j < channels; ++j ) {
      i64 value{};
      for ( usize k = 0; k < width; ++k ) value += (static_cast<i64>(x[i * width + k]) - zero) * w[j * width + k];
      if ( value != result[i * channels + j] ) return false;
      checksum += value;
    }
  for ( usize trial = 1; trial <= 5; ++trial ) {
    const auto start = mono_ns();
    u64 calls{}, elapsed{};
    do {
      for ( usize repeat = 0; repeat < 16; ++repeat ) {
        if ( !product() ) return false;
        __asm__ volatile("" ::: "memory");
      }
      calls += 16;
      elapsed = mono_ns() - start;
    } while ( elapsed < 60000000 );
    micron::io::println(rows, ",", channels, ",", width, ",", zero, ",", trial, ",", calls, ",", elapsed, ",", checksum);
  }
  return true;
}
}      // namespace

int
main()
{
  micron::io::println("rows,channels,width,input_zero,trial,calls,ns,checksum");
  return run(1, 64, 128, 0) && run(128, 64, 128, 0) && run(128, 32, 64, 0) && run(17, 7, 37, -13) ? 0 : 1;
}
