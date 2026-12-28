//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/parallel/gpu/elementwise.hpp>
#include <micron/parallel/gpu/memory.hpp>

static_assert(gpu::element<i64> && gpu::element<f32> && gpu::element<f64>);
static_assert(!gpu::element<bool> && !gpu::element<long double> && !gpu::element<const u32>);
static_assert(!micron::is_copy_constructible_v<gpu::plan<u32>>);

void
memory(cl::device &dev)
{
  sb::test_case("partial byte operations and tails");
  gpu::plan<u32> p(dev);
  gpu::buffer<u32> a, b;
  constexpr usize capacity = 520;
  check(a.allocate(dev, capacity));
  check(b.allocate(dev, capacity));
  u32 x[capacity], y[capacity];
  u32 seed = 0x4602ad39;
  for ( usize t = 0; t < 66; ++t ) {
    seed = seed * 1664525u + 1013904223u;
    usize n = t < 34 ? t : seed % sizeof(x);
    check(gpu::fill(p, a, capacity, ~0u));
    check(gpu::copy_n(p, a, b, capacity));
    check(gpu::set_n(p, a, 37, n));
    check(gpu::zero_n(p, b, n));
    check(gpu::swap_n(p, a, b, n));
    check(a.read(dev, x, capacity));
    check(b.read(dev, y, capacity));
    for ( usize i = 0; i < sizeof(x); ++i ) {
      require_true(reinterpret_cast<u8 *>(x)[i] == (i < n ? 0 : 255));
      require_true(reinterpret_cast<u8 *>(y)[i] == (i < n ? 37 : 255));
    }
  }
  require_true(gpu::fill(p, a, capacity + 1, 0) == cl::invalid_value);
  require_true(gpu::swap_n(p, a, b, sizeof(x) + 1) == cl::invalid_value);
  require_true(gpu::zero_n(p, b, sizeof(x) + 1) == cl::invalid_value);
  check(gpu::copy_n(p, a, a, capacity));
  check(gpu::swap_n(p, a, a, sizeof(x)));
  sb::end_test_case();
}

template<class T, usize W>
void
maps(cl::device &dev)
{
  sb::test_case("resident expressions and permutations");
  constexpr usize capacity = W * 8 + 9;
  gpu::plan<T, W> p(dev);
  gpu::buffer<T> a, b;
  check(a.allocate(dev, capacity));
  check(b.allocate(dev, capacity));
  T out[capacity]{};
  require_true(gpu::generate<"i">(p, a, capacity + 1) == cl::invalid_value);
  require_true(gpu::reverse(p, b, ~usize{}) == cl::invalid_value);
  require_true(gpu::divide(p, a, 1, 0) == cl::invalid_value);
  require_true(gpu::clip(p, a, 1, 5, 4) == cl::invalid_value);
  if constexpr ( micron::is_signed_v<T> ) require_true(gpu::pow(p, a, 1, -1) == cl::invalid_value);
  u32 seed = 0x9fe0c747;
  for ( usize t = 0; t < 25; ++t ) {
    seed = seed * 1664525u + 1013904223u;
    const usize sizes[] = { 0, 1, 2, W - 1, W, W + 1, 2 * W - 1, 8 * W - 1, 8 * W, 8 * W + 1, capacity - 1 };
    const usize n = t < sizeof(sizes) / sizeof(usize) ? sizes[t] : seed % capacity;
    const usize k = t % 3 == 0 ? t : t % 3 == 1 ? n + 1 : n / 2;
    auto verify = [&](const auto &buf, auto oracle) {
      check(buf.read(dev, out, n + 1));
      for ( usize j = 0; j < n; ++j ) require_true(out[j] == static_cast<T>(oracle(j)));
      require_true(out[n] == 8888);
    };
    check(gpu::fill(p, a, n + 1, 8888));
    check(gpu::move_n(p, a, b, n + 1));
    const auto stats = dev.stats();
    check(gpu::generate<"i % 5 + a">(p, a, n, 1));
    check(gpu::transform<"x * a + b">(p, a, b, n, 3, 7));
    check(gpu::transform<"x + a * y">(p, a, b, b, n, 2));
    check(gpu::for_each<"x + a">(p, b, n, 4));
    require_true(stats.blocking_calls == dev.stats().blocking_calls && dev.stats().dispatches == stats.dispatches + (n ? 4 : 0));
    verify(b, [](usize i) { return (i % 5 + 1) * 7 + 18; });
    check(gpu::add(p, b, n, 3));
    check(gpu::subtract(p, b, n, 1));
    check(gpu::multiply(p, b, n, 3));
    check(gpu::divide(p, b, n, 3));
    check(gpu::clip(p, b, n, 30, 50));
    check(gpu::pow(p, b, n, 2));
    verify(b, [](usize i) {
      usize x = (i % 5 + 1) * 7 + 20;
      x = x < 30 ? 30 : x > 50 ? 50 : x;
      return x * x;
    });
    check(gpu::iota(p, a, n, 1));
    check(gpu::reverse_copy(p, a, b, n));
    verify(b, [&](usize i) { return n - i; });
    check(gpu::reverse_copy(p, b, b, n));
    verify(b, [](usize i) { return i + 1; });
    check(gpu::shift_left(p, a, b, n, k));
    verify(b, [&](usize i) { return i + k < n ? i + k + 1 : 0; });
    check(gpu::shift_right(p, a, b, n, k));
    verify(b, [&](usize i) { return i >= k ? i - k + 1 : 0; });
    const auto moved = dev.stats().copied_bytes;
    check(gpu::rotate_left(p, a, n, k));
    verify(a, [&](usize i) { return (i + k) % n + 1; });
    check(gpu::rotate_right(p, a, n, k));
    verify(a, [](usize i) { return i + 1; });
    check(gpu::shift_left(p, a, n, 1));
    verify(a, [&](usize i) { return i + 1 < n ? i + 2 : 0; });
    check(gpu::shift_right(p, a, n, 1));
    verify(a, [](usize i) { return i ? i + 1 : 0; });
    if ( n <= 8 * W && 8 * W * sizeof(T) <= dev.info().limits.local_bytes ) require_true(dev.stats().copied_bytes == moved);
  }
  sb::end_test_case();
}

template<class T>
void
math_ops(cl::device &dev)
{
  sb::test_case("opencl math against known values");
  gpu::plan<T> p(dev);
  gpu::buffer<T> a;
  check(a.allocate(dev, 257));
  constexpr double pi = 3.14159265358979323846;
  auto test = [&](auto fn, T input, double expected) {
    check(gpu::fill(p, a, 257, input));
    check(fn(p, a, 257));
    T data[257]{};
    check(a.read(dev, data, 257));
    for ( auto v : data ) {
      double diff = static_cast<double>(v) - expected;
      double tol = sizeof(T) == 4 ? 1e-5 : 1e-12;
      require_true(diff >= -tol && diff <= tol);
    }
  };
#define TEST(NAME, IN, OUT) test(gpu::NAME<T, 128>, static_cast<T>(IN), OUT)
  TEST(absolute, -7, 7);
  TEST(sign, -7, -1);
  TEST(round, -1.5, -2);
  TEST(ceil, -1.7, -1);
  TEST(floor, -1.7, -2);
  TEST(sin, pi / 2, 1);
  TEST(cos, pi, -1);
  TEST(tan, pi / 4, 1);
  TEST(asin, 0.5, pi / 6);
  TEST(acos, 0.5, pi / 3);
  TEST(atan, 1, pi / 4);
  TEST(sinh, 1, 1.1752011936438014);
  TEST(cosh, 1, 1.5430806348152437);
  TEST(tanh, 1, 0.7615941559557649);
  TEST(asinh, 1, 0.881373587019543);
  TEST(acosh, 2, 1.3169578969248166);
  TEST(atanh, 0.5, 0.5493061443340548);
  TEST(exp, 1, 2.718281828459045);
  TEST(log, 2, 0.6931471805599453);
  TEST(log10, 100, 2);
  TEST(sqrt, 25, 5);
  TEST(cbrt, -27, -3);
  TEST(degrees, pi / 4, 45);
  TEST(radians, 90, pi / 2);
#undef TEST
  sb::end_test_case();
}

inline constexpr char store[] = "kernel void test(global T *out) { if (!get_global_id(0)) out[0] = W; }";
inline constexpr char pair_store[] = "kernel void test(global T *out, global T *in) { if (!get_global_id(0)) out[0] = in[0]; }";
inline constexpr char failure[] = "#error deliberate_failure\n";

void
errors(cl::device &dev)
{
  sb::test_case("build log recovery cache and foreign buffers");
  cl::device other;
  gpu::plan<u32> p(dev), inactive(other);
  gpu::buffer<u32> out;
  check(out.allocate(dev, 1));
  require_true(inactive.check(0) == cl::invalid_context);
  require_true(inactive.reserve(1) == cl::invalid_context);
  require_true(p.check(gpu::max_count + 1) == cl::invalid_value);
  require_true(p.launch<store>(nullptr, 1) == cl::invalid_value);
  require_true(p.launch<store>("test", 0) == cl::invalid_value);
  require_true(p.build_log(nullptr, 0) == cl::invalid_program);
  require_true(p.launch<failure>("test", 1) == cl::build_failure);
  usize required{};
  check(p.build_log(nullptr, 0, &required));
  require_true(required > 1);
  require_true(p.launch<store>("missing", 1) == cl::api::value::cl_invalid_kernel_name);
  require_true(p.launch<store>("test", 1) == cl::invalid_kernel_args);
  cl::program probe;
  const i32 built = dev.build(probe, gpu::__source<u32, 128, store>.data(), "-cl-std=CL1.2 -cl-kernel-arg-info");
  if ( built != cl::api::value::cl_invalid_build_options ) {
    check(built);
    cl::kernel<1> fn;
    check(dev.create(fn, probe, "test"));
    cl::api::cl_kernel_arg_address_qualifier address{};
    if ( !cl::api::clGetKernelArgInfo(fn.native_handle(), 0, cl::api::value::cl_kernel_arg_address_qualifier, sizeof(address), &address,
                                      nullptr) ) {
      require_true(address == cl::api::value::cl_kernel_arg_address_global);
      const auto before = dev.stats().dispatches;
      require_true(p.launch<store>("test", 1, usize{}) == cl::invalid_arg_size);
      require_true(dev.stats().dispatches == before);
    }
  }
  cl::buffer scalar;
  require_true(other.allocate_host(scalar, 4) == cl::invalid_context);
  require_true(dev.allocate_host(scalar, 0) == cl::invalid_buffer_size);
  check(dev.allocate_host(scalar, 8));
  require_true(dev.allocate_host(scalar, 8) == cl::invalid_operation);
  cl::api::cl_mem_flags flags{};
  check(cl::api::clGetMemObjectInfo(scalar.native_handle(), cl::api::value::cl_mem_flags, sizeof(flags), &flags, nullptr));
  require_true(flags & cl::api::value::cl_mem_alloc_host_ptr);
  open_device(other);
  gpu::buffer<u32> foreign;
  check(foreign.allocate(other, 1));
  require_true(p.check(1, out, foreign) == cl::invalid_context);
  check(p.check(0, foreign));
  require_true(p.launch<store>("test", 1, foreign.storage()) == cl::invalid_context);
  gpu::buffer<u32> input, output;
  check(input.allocate(dev, 1, cl::buffer_access::read_only));
  check(output.allocate(dev, 1, cl::buffer_access::write_only));
  require_true(input.storage().native_context() == dev.native_context());
  require_true(input.storage().readable() && !input.storage().writable());
  require_true(!output.storage().readable() && output.storage().writable());
  check(p.read(1, input, out));
  check(p.write(1, output, out));
  check(p.update(1, out));
  check(p.update(0, input, output));
  require_true(p.read(1, output) == cl::invalid_operation);
  require_true(p.write(1, input) == cl::invalid_operation);
  require_true(p.update(1, input) == cl::invalid_operation);
  require_true(p.update(1, output) == cl::invalid_operation);
  const auto stats = dev.stats();
  require_true(gpu::iota(p, input, 1) == cl::invalid_operation);
  require_true(gpu::transform<"x">(p, output, out, 1) == cl::invalid_operation);
  require_true(gpu::add(p, output, 1, 1) == cl::invalid_operation);
  require_true(gpu::swap_n(p, out, input, 1) == cl::invalid_operation);
  require_true(gpu::swap_n(p, out, foreign, 1) == cl::invalid_context);
  require_true(gpu::reverse_copy(p, output, out, 1) == cl::invalid_operation);
  require_true(dev.stats().dispatches == stats.dispatches);
  const u32 src = 7;
  check(input.write(dev, &src, 1));
  check(gpu::transform<"x+1">(p, input, output, 1));
  u32 copy{};
  check(output.read(dev, &copy, 1));
  require_true(copy == 8);
  const auto refs = [&] {
    u32 count{};
    check(
        cl::api::clGetMemObjectInfo(out.storage().native_handle(), cl::api::value::cl_mem_reference_count, sizeof(count), &count, nullptr));
    return count;
  };
  const u32 before = refs();
  require_true(p.launch<pair_store>("test", 1, out.storage(), foreign.storage()) == cl::invalid_context);
  require_true(refs() == before);
  check(p.launch<store>("test", 1, out.storage()));
  u32 v{};
  check(out.read(dev, &v, 1));
  require_true(v == p.width);
  check(dev.finish());
  require_true(refs() == before);
  require_true(p.launch<store>("test", 1, u64{}) == cl::invalid_arg_size);
  check(p.reserve(512, 16));
  const auto allocations = dev.stats().allocations;
  check(p.reserve(3, 8));
  require_true(dev.stats().allocations == allocations);
  p.reset();
  require_true(!p.scratch().size() && !p.scratch(true).size() && p.build_log(nullptr, 0) == cl::invalid_program);
  check(p.launch<store>("test", 1, out.storage()));
  if ( !dev.info().limits.fp64 ) {
    gpu::plan<double> unsupported(dev);
    require_true(unsupported.launch<store>("test", 1, out.storage()) == cl::invalid_operation);
  }
  sb::end_test_case();
}

template<class T>
void
wrap(cl::device &dev)
{
  sb::test_case("signed arithmetic at the limits");
  gpu::plan<T> p(dev);
  gpu::buffer<T> a;
  check(a.allocate(dev, 2));
  constexpr T lo = micron::numeric_limits<T>::min(), hi = micron::numeric_limits<T>::max();
  T out[2]{};
  check(gpu::iota(p, a, 2, hi));
  check(a.read(dev, out, 2));
  require_true(out[0] == hi && out[1] == lo);
  check(gpu::divide(p, a, 2, -1));
  check(gpu::absolute(p, a, 2));
  check(a.read(dev, out, 2));
  require_true(out[0] == hi && out[1] == lo);
  check(gpu::add(p, a, 2, 1));
  check(gpu::subtract(p, a, 2, 1));
  check(gpu::multiply(p, a, 2, 2));
  check(gpu::pow(p, a, 2, 3));
  check(a.read(dev, out, 2));
  require_true(out[0] == -8 && !out[1]);
  sb::end_test_case();
}

int
main()
{
  cl::device dev;
  open_device(dev);
  memory(dev);
  wrap<i32>(dev);
  wrap<i64>(dev);
  maps<i32, 128>(dev);
  maps<u64, 32>(dev);
  math_ops<f32>(dev);
  if ( dev.info().limits.fp64 ) math_ops<f64>(dev);
  errors(dev);
  return 1;
}
