//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include <micron/algorithm/accumulate.hpp>
#include <micron/algorithm/algorithm.hpp>
#include <micron/algorithm/gpu/algorithm.hpp>
#include <micron/io/console.hpp>
#include <micron/linux/sys/time.hpp>
#include <micron/parallel/gpu/algo.hpp>
#include <micron/slice.hpp>
#include <micron/sort/sort.hpp>
#include <micron/vector/vector.hpp>

namespace gpu = micron::parallel::gpu;
namespace host = micron::gpu;
namespace cl = micron::cl;
using gpu::predicate;
using micron::io::println;

namespace
{
constexpr usize samples = 11;
volatile u64 sink{};

u64
now_ns()
{
  micron::timespec_t time{};
  micron::clock_gettime(micron::clock_monotonic, time);
  return static_cast<u64>(time.tv_sec) * 1000000000ull + time.tv_nsec;
}

void
check(i32 e)
{
  if ( e ) {
    println("opencl error ", e);
    micron::sys_group_exit(2);
  }
}

struct suite {
  cl::device &dev;
  usize n;
  const char *type;

  void
  report(const char *name, u64 first, const u64 *timings, const micron::gfx::compute_stats &before) const
  {
    const auto &s = dev.stats();
    static bool printed = false;
    println(printed ? "," : "", "[\"", name, "\",\"", type, "\",", n, ",", first, ",", timings[0], ",", timings[samples / 2], ",",
            timings[9], ",", s.dispatches - before.dispatches, ",", s.uploaded_bytes - before.uploaded_bytes, ",",
            s.downloaded_bytes - before.downloaded_bytes, ",", s.copied_bytes - before.copied_bytes, ",",
            s.filled_bytes - before.filled_bytes, ",", s.allocations - before.allocations, ",", s.blocking_calls - before.blocking_calls,
            "]");
    printed = true;
  }

  template<class Fn, class Prepare>
  void
  run(const char *name, Fn fn, Prepare prepare) const
  {
    u64 timings[samples]{}, first{};
    micron::gfx::compute_stats before{};
    for ( usize i = 0; i < samples + 2; ++i ) {
      prepare();
      before = dev.stats();
      const u64 start = now_ns();
      check(fn());
      const auto &s = dev.stats();
      if ( s.blocking_calls == before.blocking_calls
           && (s.dispatches != before.dispatches || s.copied_bytes != before.copied_bytes || s.filled_bytes != before.filled_bytes) )
        check(dev.finish());
      const u64 elapsed = now_ns() - start;
      if ( !i ) first = elapsed;
      if ( i < 2 ) continue;
      usize j = i - 2;
      for ( ; j && timings[j - 1] > elapsed; --j ) timings[j] = timings[j - 1];
      timings[j] = elapsed;
    }
    report(name, first, timings, before);
  }

  template<class Fn>
  void
  run(const char *name, Fn fn) const
  {
    run(name, fn, [] { });
  }
};

void
integers(cl::device &dev, usize n)
{
  suite bench{ dev, n, "u32" };
  gpu::plan<u32> p(dev);
  gpu::buffer<u32> x, y, z;
  host::workspace<u32> ws(dev);
  micron::vector<u32> a(n, 0), b(n, 0), out(n, 0), prefix(n + 1, 0);
  u32 seed = 0x94ac6975;
  for ( usize i = 0; i < n; ++i ) {
    seed = 1664525u * seed + 1013904223u;
    a[i] = seed >> 8;
    b[i] = i;
  }
  check(x.allocate(dev, n));
  check(y.allocate(dev, n));
  check(z.allocate(dev, n + 1));
  check(x.write(dev, a.data(), n));
  check(y.write(dev, b.data(), n));
  auto restore = [&] {
    check(x.copy_to(dev, z, n));
    check(dev.finish());
  };
  auto reset = [&] { micron::copy_n(a.data(), out.data(), n); };
  u64 total{};
  u32 value{};
  usize at{};
  bool answer{};
  double mean{};
  bench.run("cpu.transform", [&] {
    micron::transform(a.begin(), a.end(), b.begin(), out.begin(), [](u32 v, u32 w) { return v * 3u + w; });
    asm volatile("" ::: "memory");
    return 0;
  });
  bench.run("cpu.sum", [&] {
    sink = micron::accumulate(a.begin(), a.end(), u64{});
    return 0;
  });
  bench.run("cpu.scan", [&] {
    micron::inclusive_scan(a.begin(), a.end(), out.begin());
    asm volatile("" ::: "memory");
    return 0;
  });
  bench.run(
      "cpu.sort",
      [&] {
        micron::sort::sort(out);
        asm volatile("" ::: "memory");
        return 0;
      },
      reset);

#define RUN(NAME, ...) bench.run(NAME, [&] { return __VA_ARGS__; })
#define MUTATE(NAME, ...) bench.run(NAME, [&] { return __VA_ARGS__; }, restore)
#define HOST(NAME, ...) bench.run("host." NAME, [&] { return __VA_ARGS__; }, reset)
  RUN("transform", gpu::transform<"x*a+y">(p, x, y, z, n, 3));
  RUN("host.transform", host::transform<"x*a+y">(ws, a, b, out, 3));
  RUN("unary", gpu::transform<"x*a+b">(p, x, z, n, 3, 7));
  RUN("host.unary", host::transform<"x*a+b">(ws, a, out, 3, 7));
  MUTATE("for_each", gpu::for_each<"x*a+b">(p, z, n, 3, 7));
  HOST("for_each", host::for_each<"x*a+b">(ws, out, 3, 7));
  MUTATE("multiply_add", [&] {
    if ( i32 e = gpu::multiply(p, z, n, 3) ) return e;
    return gpu::add(p, z, n, 7);
  }());
  RUN("batch16.transform", [&] {
    for ( usize i = 0; i < 16; ++i )
      if ( i32 e = gpu::transform<"x*a+y">(p, x, y, z, n, 3) ) return e;
    return 0;
  }());
  MUTATE("batch16.for_each", [&] {
    for ( usize i = 0; i < 16; ++i )
      if ( i32 e = gpu::for_each<"x*a+b">(p, z, n, 3, 7) ) return e;
    return 0;
  }());
  MUTATE("batch16.multiply_add", [&] {
    for ( usize i = 0; i < 16; ++i ) {
      if ( i32 e = gpu::multiply(p, z, n, 3) ) return e;
      if ( i32 e = gpu::add(p, z, n, 7) ) return e;
    }
    return 0;
  }());
  RUN("generate", gpu::generate<"i*a+b">(p, z, n, 3, 7));
  RUN("host.generate", host::generate<"i*a+b">(ws, out, 3, 7));
  RUN("iota", gpu::iota(p, z, n, 9));
  RUN("host.iota", host::iota(ws, out, 9));
  RUN("fill", gpu::fill(p, z, n, 7));
  RUN("host.fill", host::fill(ws, out, 7));
  MUTATE("reverse", gpu::reverse(p, z, n));
  HOST("reverse", host::reverse(ws, out));
  RUN("reverse_copy", gpu::reverse_copy(p, x, z, n));
  RUN("host.reverse_copy", host::reverse_copy(ws, a, out));
  MUTATE("shift_left", gpu::shift_left(p, z, n, 137));
  HOST("shift_left", host::shift_left(ws, out, 137));
  MUTATE("shift_right", gpu::shift_right(p, z, n, 137));
  HOST("shift_right", host::shift_right(ws, out, 137));
  MUTATE("rotate_left", gpu::rotate_left(p, z, n, 137));
  HOST("rotate_left", host::rotate_left(ws, out, 137));
  MUTATE("rotate_right", gpu::rotate_right(p, z, n, 137));
  HOST("rotate_right", host::rotate_right(ws, out, 137));
  MUTATE("add", gpu::add(p, z, n, 7));
  HOST("add", host::add(ws, out, 7));
  MUTATE("subtract", gpu::subtract(p, z, n, 7));
  HOST("subtract", host::subtract(ws, out, 7));
  MUTATE("multiply", gpu::multiply(p, z, n, 3));
  HOST("multiply", host::multiply(ws, out, 3));
  MUTATE("divide", gpu::divide(p, z, n, 3));
  HOST("divide", host::divide(ws, out, 3));
  MUTATE("pow", gpu::pow(p, z, n, 3));
  HOST("pow", host::pow(ws, out, 3));
  MUTATE("clip", gpu::clip(p, z, n, 3, 8388608));
  HOST("clip", host::clip(ws, out, 3, 8388608));
  RUN("copy_n", gpu::copy_n(p, x, z, n));
  RUN("move_n", gpu::move_n(p, x, z, n));
  RUN("set_n", gpu::set_n(p, z, 7, n * 4));
  RUN("zero_n", gpu::zero_n(p, z, n * 4));
  RUN("swap_n", gpu::swap_n(p, x, z, n * 4));
  check(x.write(dev, a.data(), n));
#define QUERY(NAME, ...)                                                                                                                   \
  RUN(#NAME, gpu::NAME(p, x, n, __VA_ARGS__));                                                                                             \
  RUN("host." #NAME, host::NAME(ws, a, __VA_ARGS__))
  QUERY(sum, total);
  QUERY(reduce<gpu::reduction::product>, 1, total);
  RUN("host.accumulate", host::accumulate(ws, a, 3, total));
  QUERY(mean, mean);
  QUERY(min, value);
  QUERY(max, value);
  QUERY(min_at, at);
  QUERY(max_at, at);
  QUERY(count, 5, at);
  QUERY(count_if<predicate::gt>, 8388608, at);
  QUERY(contains, ~0u, answer);
  QUERY(find, ~0u, at);
  QUERY(find_last, ~0u, at);
  QUERY(find_if<predicate::eq>, ~0u, at);
  QUERY(find_if_not<predicate::ne>, ~0u, at);
  QUERY(find_last_if<predicate::eq>, ~0u, at);
  QUERY(find_last_if_not<predicate::ne>, ~0u, at);
  QUERY(any_of<predicate::eq>, ~0u, answer);
  QUERY(none_of<predicate::eq>, ~0u, answer);
  QUERY(all_of<predicate::ne>, ~0u, answer);
  QUERY(adjacent_find, at);
  QUERY(search_n, 8, 7, at);
#undef QUERY
  RUN("is_sorted", gpu::is_sorted(p, y, n, answer));
  RUN("host.is_sorted", host::is_sorted(ws, b, answer));
  RUN("inner_product", gpu::inner_product(p, x, y, n, 1, total));
  RUN("host.inner_product", host::inner_product(ws, a, b, 1, total));
  RUN("equal", gpu::equal(p, x, x, n, answer));
  RUN("host.equal", host::equal(ws, a, a, answer));
  RUN("mismatch", gpu::mismatch(p, x, x, n, at));
  RUN("host.mismatch", host::mismatch(ws, a, a, at));
  micron::aggregate_array<u32, 4> pattern{ 0, 1, 2, 3 };
  RUN("search", gpu::search(p, x, y, n, 4, at));
  RUN("host.search", host::search(ws, a, pattern, at));
  RUN("scan", gpu::scan(p, x, z, n));
  RUN("batch16.scan", [&] {
    for ( usize i = 0; i < 16; ++i )
      if ( i32 e = gpu::scan(p, x, z, n) ) return e;
    return 0;
  }());
  RUN("inclusive_scan", gpu::inclusive_scan(p, x, z, n, 1));
  RUN("host.inclusive_scan", host::inclusive_scan(ws, a, out, 1));
  RUN("exclusive_scan", gpu::exclusive_scan(p, x, z, n, 1));
  RUN("host.exclusive_scan", host::exclusive_scan(ws, a, out, 1));
  RUN("scanl", gpu::scanl(p, x, z, n, 1));
  RUN("host.scanl", host::scanl(ws, a, prefix, 1));
  RUN("adjacent_difference", gpu::adjacent_difference(p, x, z, n));
  MUTATE("adjacent_difference.inplace", gpu::adjacent_difference(p, z, z, n));
  RUN("host.adjacent_difference", host::adjacent_difference(ws, a, out));
  RUN("filter", gpu::filter<predicate::gt>(p, x, z, n, 8388608, at));
  RUN("host.filter", host::filter<predicate::gt>(ws, a, out, 8388608, at));
  RUN("where", gpu::where<predicate::gt>(p, x, z, n, 15099494, at));
  RUN("host.where", host::where<predicate::gt>(ws, a, out, 15099494, at));
  RUN("unique", gpu::unique(p, x, z, n, at));
  RUN("host.unique", host::unique(ws, a, out, at));
  MUTATE("sort", gpu::sort(p, z, n));
  HOST("sort", host::sort(ws, out));
  MUTATE("stable", gpu::stable(p, z, n));
  HOST("stable", host::stable(ws, out));
  MUTATE("merge_sort", gpu::merge(p, z, n));
  micron::raw_slice<u32> left(b.begin(), n / 2), right(b.begin(), n - n / 2);
  RUN("merge", gpu::merge(p, y, y, z, n / 2, n - n / 2));
  RUN("host.merge", host::merge(ws, left, right, out));
}

void
floats(cl::device &dev, usize n)
{
  suite bench{ dev, n, "f32" };
  gpu::plan<float> p(dev);
  gpu::buffer<float> x, z;
  host::workspace<float> ws(dev);
  micron::vector<float> a(n, 0.0f), out(n, 0.0f);
  for ( usize i = 0; i < n; ++i ) a[i] = 0.125f + (i % 256) / 512.0f;
  check(x.allocate(dev, n));
  check(z.allocate(dev, n));
  check(x.write(dev, a.data(), n));
  auto restore = [&] {
    check(x.copy_to(dev, z, n));
    check(dev.finish());
  };
  auto reset = [&] { micron::copy_n(a.data(), out.data(), n); };
  float value{};
  RUN("geomean", gpu::geomean(p, x, n, value));
  RUN("host.geomean", host::geomean(ws, a, value));
  RUN("harmonicmean", gpu::harmonicmean(p, x, n, value));
  RUN("host.harmonicmean", host::harmonicmean(ws, a, value));
#define MATH(NAME)                                                                                                                         \
  MUTATE(#NAME, gpu::NAME(p, z, n));                                                                                                       \
  HOST(#NAME, host::NAME(ws, out))
  MATH(absolute);
  MATH(sign);
  MATH(round);
  MATH(ceil);
  MATH(floor);
  MATH(sin);
  MATH(cos);
  MATH(tan);
  MATH(asin);
  MATH(acos);
  MATH(atan);
  MATH(sinh);
  MATH(cosh);
  MATH(tanh);
  MATH(asinh);
  MATH(atanh);
  MATH(exp);
  MATH(log);
  MATH(log10);
  MATH(sqrt);
  MATH(cbrt);
  MATH(degrees);
  MATH(radians);
  for ( usize i = 0; i < n; ++i ) a[i] += 1.0f;
  check(x.write(dev, a.data(), n));
  MATH(acosh);
#undef MATH
#undef HOST
#undef MUTATE
#undef RUN
}
}      // namespace

int
main()
{
  cl::device dev;
  for ( u32 i = 0;; ++i ) {
    cl::device_info info{};
    check(cl::query_device(i, info));
    if ( !info.adapter.gpu || !info.available || !info.compiler || !info.supports_1_2() ) continue;
    check(dev.open(i));
    break;
  }
  println(R"({"device":")", dev.info().adapter.name.data(), R"(","driver":")", dev.info().driver.data(), R"(","width":128,"samples":)",
          samples, ",");
  println(
      R"("columns":["operation","type","elements","first_ns","min_ns","median_ns","p90_ns","kernels","upload_bytes","download_bytes","copy_bytes","fill_bytes","allocations","blocking_calls"],"rows":[)");
  constexpr usize sizes[]{ 1024, 65537, 1048576 };
  for ( usize n : sizes ) {
    integers(dev, n);
    floats(dev, n);
  }
  println("]}");
  return 0;
}
