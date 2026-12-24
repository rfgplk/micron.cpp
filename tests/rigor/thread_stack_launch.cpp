//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1
#include "../../src/math/matrix/pack.hpp"
#include "../../src/thread/thread.hpp"
#include "../snowball/snowball.hpp"

namespace mc = micron;
namespace pk = mc::math::matrix::pack;

namespace
{
constexpr usize kib = 1024;
#if defined(__micron_arch_arm64) && !defined(__micron_freestanding)
constexpr usize small = 192 * kib;      // GNU pthreads require 128 KiB above the guard
#else
constexpr usize small = 128 * kib;
#endif
struct large_value {
  byte bytes[small + 32 * kib];
};

large_value source{};
usize original_low, original_high;

[[gnu::noinline]] bool
read_value(const large_value &v)
{
  const auto addr = reinterpret_cast<usize>(&v);
  if ( &v == &source || (addr >= original_low && addr < original_high) ) return false;
  for ( usize i = 0; i < sizeof(v.bytes); i += 1023 )
    if ( v.bytes[i] != static_cast<byte>(i * 3 + 17) ) return false;
  return true;
}

template<usize Bytes>
mc::thread_attr_t
prepare()
{
  auto *base = mc::addrmap(Bytes);
  sb::require(!mc::mmap_failed(base));
  original_low = reinterpret_cast<usize>(base);
  original_high = original_low + Bytes;
  return mc::__thread_attr_with_stack(mc::posix::getpid(), mc::posix::sched_other, base, Bytes);
}

template<usize Bytes>
void
large_argument()
{
  auto a = prepare<Bytes>();
  mc::group_thread<Bytes> worker(a, read_value, source);
  sb::require(worker.template result<bool>());
  sb::require(worker.join() == 0);
}

[[gnu::noinline]] bool
multiply(double *parent_a, double *parent_b)
{
  double *a = pk::__tls_pack_a<double>(), *b = pk::__tls_pack_b<double>();
  if ( !a || !b || a == parent_a || b == parent_b || a == b ) return false;
  if ( (reinterpret_cast<usize>(a) | reinterpret_cast<usize>(b)) & 63 ) return false;
  a[pk::workspace<double>::a_capacity - 1] = 9;
  b[pk::workspace<double>::b_capacity - 1] = 10;
  alignas(64) const double lhs[] = { 1, 2, 3, 4, 5, 6 }, rhs[] = { 1, 0, 0, 1, 1, 1 };
  alignas(64) double dst[4] = {};
  pk::gemm_blocked_aligned<double>(2, 2, 3, 1, lhs, 3, 1, rhs, 2, 1, 0, dst, 2, 1);
  return dst[0] == 4 && dst[1] == 5 && dst[2] == 10 && dst[3] == 11 && a == pk::__tls_pack_a<double>() && b == pk::__tls_pack_b<double>();
}
}      // namespace

int
main()
{
  sb::test_case("512 KiB workers can start with packed matrix kernels in the main image");
  double *a = pk::__tls_pack_a<double>(), *b = pk::__tls_pack_b<double>();
  *a = 75;
  *b = 53;
  for ( unsigned i = 0; i < 4; ++i ) {
    auto attr = prepare<512 * kib>();
    mc::group_thread<512 * kib> worker(attr, multiply, a, b);
    sb::require(worker.result<bool>());
    sb::require(worker.join() == 0);
    sb::require(*a == 75 && *b == 53);
  }
  sb::end_test_case();

  sb::test_case("a decayed argument larger than the stack stays in the launch box");
  for ( usize i = 0; i < sizeof(source.bytes); ++i ) source.bytes[i] = static_cast<byte>(i * 3 + 17);
  large_argument<small>();
  large_argument<256 * kib>();
  large_argument<512 * kib>();
  original_low = original_high = 0;
  mc::thread<small> regular(read_value, source);
  sb::require(regular.result<bool>());
  sb::require(regular.join() == 0);
  mc::auto_thread<small> automatic(read_value, source);
  sb::require(automatic.result<bool>());
  sb::require(automatic.join() == 0);
  sb::end_test_case();
  return 1;
}
