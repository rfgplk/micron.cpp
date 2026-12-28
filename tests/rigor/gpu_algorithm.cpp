//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/algorithm/gpu/algorithm.hpp>
#include <micron/slice.hpp>

namespace host = micron::gpu;
using host::predicate;

void
queries(cl::device &dev)
{
  sb::test_case("scalar results over host containers");
  host::workspace<i32> ws(dev);
  const micron::aggregate_array<i32, 7> a{ 1, 2, 2, 3, -4, -4, 1 };
  micron::vector<i32> b{ 1, 2, 2, 3, -4, -4, 1 };
  const micron::aggregate_array<i32, 3> sub{ 3, -4, -4 };
  i64 total{};
  check(host::sum(ws, a, total));
  require_true(total == 1);
  check(host::accumulate(ws, a, 11, total));
  require_true(total == 12);
  check(host::reduce<host::reduction::product>(ws, a, 2, total));
  require_true(total == 384);
  const auto stats = dev.stats();
  check(host::inner_product(ws, a, b, 1, total));
  require_true(dev.stats().blocking_calls == stats.blocking_calls + 1);
  require_true(dev.stats().downloaded_bytes == stats.downloaded_bytes + sizeof(total));
  require_true(total == 52);
  double mean{};
  check(host::mean(ws, a, mean));
  require_true(mean > 0.1428 && mean < 0.1429);
  bool found{};
  check(host::is_sorted(ws, a, found));
  require_true(!found);
  check(host::contains(ws, a, -4, found));
  require_true(found);
  check(host::any_of<predicate::gt>(ws, a, 2, found));
  require_true(found);
  check(host::all_of<predicate::le>(ws, a, 2, found));
  require_true(!found);
  check(host::none_of<predicate::lt>(ws, a, -4, found));
  require_true(found);
  check(host::equal(ws, a, b, found));
  require_true(found);
  check(host::equal(ws, a, sub, found));
  require_true(!found);
  i32 val{};
  check(host::min(ws, a, val));
  require_true(val == -4);
  check(host::max(ws, a, val));
  require_true(val == 3);
  usize n{};
#define INDEX(CALL, EXPECTED)                                                                                                              \
  check(host::CALL);                                                                                                                       \
  require_true(n == EXPECTED)
  INDEX(min_at(ws, a, n), 4);
  INDEX(max_at(ws, a, n), 3);
  INDEX(count(ws, a, 2, n), 2);
  INDEX(count_if<predicate::ne>(ws, a, 1, n), 5);
  INDEX(find(ws, a, 2, n), 1);
  INDEX(find(ws, a, 99, n), 7);
  INDEX(find_last(ws, a, 2, n), 2);
  INDEX(find_if<predicate::gt>(ws, a, 1, n), 1);
  INDEX(find_if_not<predicate::le>(ws, a, 1, n), 1);
  INDEX(find_last_if<predicate::lt>(ws, a, 1, n), 5);
  INDEX(find_last_if_not<predicate::ge>(ws, a, 1, n), 5);
  INDEX(adjacent_find(ws, a, n), 1);
  INDEX(search(ws, a, sub, n), 3);
  INDEX(search_n(ws, a, 2, -4, n), 4);
  b[5] = 4;
  INDEX(mismatch(ws, a, b, n), 5);
#undef INDEX
  require_true(host::inner_product(ws, a, sub, 0, total) == cl::invalid_value);
  sb::end_test_case();
}

void
containers(cl::device &dev)
{
  sb::test_case("deterministic host operations and staging reuse");
  host::workspace<i32> ws(dev);
  u32 seed = 0xabc3916c;
  for ( usize t = 0; t < 20; ++t ) {
    seed = 1664525u * seed + 1013904223u;
    const usize n = t < 3 ? t : seed % 4103;
    micron::vector<i32> x(n, 0), y(n, 0), out(n + 1, 333);
    check(host::generate<"(i * a + b) % 17">(ws, x, 3, 7));
    check(host::iota(ws, y, 2));
    check(host::transform<"x * a + y">(ws, x, y, out, 5));
    require_true(out[n] == 333);
    for ( usize i = 0; i < n; ++i ) require_true(out[i] == static_cast<i32>((i * 3 + 7) % 17 * 5 + i + 2));
    const auto stats = dev.stats();
    check(host::transform<"x + a">(ws, x, x, 1));
    check(host::for_each<"x - a">(ws, x, 1));
    require_true(dev.stats().allocations == stats.allocations && dev.stats().uploaded_bytes == stats.uploaded_bytes + 2 * n * sizeof(i32));
    check(host::add(ws, x, 3));
    check(host::subtract(ws, x, 2));
    check(host::multiply(ws, x, 4));
    check(host::divide(ws, x, 2));
    check(host::clip(ws, x, 3, 31));
    check(host::pow(ws, x, 2));
    for ( usize i = 0; i < n; ++i ) {
      i32 v = ((i * 3 + 7) % 17 + 1) * 2;
      v = v < 3 ? 3 : v > 31 ? 31 : v;
      require_true(x[i] == v * v);
    }
    check(host::inclusive_scan(ws, x, out, 10));
    i32 acc = 10;
    for ( usize i = 0; i < n; ++i ) require_true(out[i] == (acc += x[i]));
    check(host::exclusive_scan(ws, x, out, 10));
    acc = 10;
    for ( usize i = 0; i < n; ++i ) {
      require_true(out[i] == acc);
      acc += x[i];
    }
    check(host::scanl(ws, x, out, 10));
    require_true(out[n] == acc);
    check(host::adjacent_difference(ws, out, out));
    for ( usize i = 0; i < n; ++i ) require_true(out[i + 1] == x[i]);
    check(host::reverse_copy(ws, x, y));
    check(host::reverse(ws, y));
    check(host::rotate_left(ws, y, 7));
    check(host::rotate_right(ws, y, 7));
    for ( usize i = 0; i < n; ++i ) require_true(x[i] == y[i]);
    check(host::shift_left(ws, y, 2));
    check(host::shift_right(ws, y, 2));
    for ( usize i = 0; i < n; ++i ) require_true(y[i] == (i < 2 ? 0 : x[i]));
    usize k{}, j{};
    check(host::filter<predicate::lt>(ws, x, y, 311, k));
    for ( usize i = 0; i < n; ++i )
      if ( x[i] < 311 ) require_true(y[j++] == x[i]);
    require_true(k == j);
    check(host::where<predicate::lt>(ws, x, x, 311, k));
    for ( usize i = 0; i < k; ++i ) require_true(x[i] == y[i]);
    check(host::sort(ws, x));
    for ( usize i = 1; i < n; ++i ) require_true(x[i - 1] <= x[i]);
    check(host::unique(ws, x, y, k));
    j = 0;
    for ( usize i = 0; i < n; ++i )
      if ( !i || x[i - 1] != x[i] ) require_true(y[j++] == x[i]);
    require_true(k == j);
  }
  micron::aggregate_array<i32, 3> a{ 0, 3, 5 }, b{ 1, 3, 4 };
  micron::aggregate_array<i32, 6> merged;
  check(host::merge(ws, a, b, merged));
  i32 expected[]{ 0, 1, 3, 3, 4, 5 };
  for ( usize i = 0; i < 6; ++i ) require_true(merged[i] == expected[i]);
  micron::raw_slice<i32> bad(nullptr, 2), shorter(a.begin(), 2);
  require_true(host::reverse(ws, bad) == cl::invalid_value);
  require_true(host::inclusive_scan(ws, a, shorter) == cl::invalid_value);
  require_true(host::scanl(ws, a, a) == cl::invalid_value);
  require_true(host::transform<"x+y">(ws, a, shorter, b) == cl::invalid_value);
  require_true(host::divide(ws, b, 0) == cl::invalid_value && b[1] == 3);
  require_true(host::for_each<"x + missing_symbol">(ws, b) == cl::build_failure);
  check(host::add(ws, b, 3));
  require_true(b[0] == 4 && b[1] == 6 && b[2] == 7);
  ws.reset();
  require_true(!ws.x.size() && !ws.y.size() && !ws.z.size());
  check(host::add(ws, b, 1));
  require_true(b[2] == 8);
  sb::end_test_case();
}

void
capacities(cl::device &dev)
{
  sb::test_case("signed sizes are checked before early returns, staging or download");

  struct view {
    i32 data[5]{ 1, 2, 3, 4, 5 };
    i32 capacity = -1;

    i32 *
    begin()
    {
      return data;
    }

    const i32 *
    begin() const
    {
      return data;
    }

    i32
    size() const
    {
      return capacity;
    }
  } out;

  host::workspace<i32> ws(dev);
  const micron::aggregate_array<i32, 2> in{ 7, 9 };
  usize count = 15;
  check(ws.reserve(ws.x, 2));
  check(gpu::fill(ws.work, ws.x, 2, 77));
  const auto before = dev.stats();
  require_true(ws.download(ws.x, out, 2) == cl::invalid_value);
  require_true(host::transform<"x">(ws, in, out) == cl::invalid_value);
  require_true(host::transform<"x+y">(ws, in, in, out) == cl::invalid_value);
  require_true(host::unique(ws, in, out, count) == cl::invalid_value);
  require_true(host::scanl(ws, in, out) == cl::invalid_value);
  require_true(host::merge(ws, in, in, out) == cl::invalid_value);
  require_true(host::set_union(ws, in, in, out, count) == cl::invalid_value);
  require_true(host::top_k(ws, in, out, 2) == cl::invalid_value);
  view valid;
  valid.capacity = 2;
  bool equal = true;
  require_true(host::partial_sort(ws, out, 0) == cl::invalid_value);
  require_true(host::partial_sort_copy(ws, out, valid, 0) == cl::invalid_value);
  require_true(host::top_k(ws, out, valid, 1) == cl::invalid_value);
  require_true(host::equal(ws, out, in, equal) == cl::invalid_value && equal);
  require_true(host::search(ws, in, out, count) == cl::invalid_value);
  require_true(host::merge(ws, out, in, valid) == cl::invalid_value);
  require_true(count == 15 && out.data[0] == 1 && out.data[4] == 5);
  require_true(dev.stats().uploaded_bytes == before.uploaded_bytes && dev.stats().downloaded_bytes == before.downloaded_bytes);
  require_true(dev.stats().dispatches == before.dispatches && dev.stats().allocations == before.allocations);
  out.capacity = 2;
  check(host::reverse_copy(ws, in, out));
  require_true(out.data[0] == 9 && out.data[1] == 7 && out.data[2] == 3);
  sb::end_test_case();
}

void
math_ops(cl::device &dev)
{
  sb::test_case("host floating point operations");
  host::workspace<float> ws(dev);
  micron::aggregate_array<float, 33> a;
  constexpr double pi = 3.14159265358979323846;
#define TEST(NAME, IN, OUT)                                                                                                                \
  check(host::fill(ws, a, static_cast<float>(IN)));                                                                                        \
  check(host::NAME(ws, a));                                                                                                                \
  for ( float v : a ) require_true(v > (OUT) - 1e-5 && v < (OUT) + 1e-5)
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
  check(host::fill(ws, a, 2.0f));
  check(host::stable(ws, a));
  float result{};
  check(host::geomean(ws, a, result));
  require_true(result > 1.999f && result < 2.001f);
  check(host::harmonicmean(ws, a, result));
  require_true(result == 2);
  sb::end_test_case();
}

void
shared_inputs(cl::device &dev)
{
  sb::test_case("identical inputs and shared prefixes use one upload");
  host::workspace<float> ws(dev);
  micron::aggregate_array<float, 4> a{ 1, 2, 3, 4 };
  micron::raw_slice<float> same(a.begin(), 4), prefix(a.begin(), 2), shifted(a.begin() + 1, 2);
  micron::aggregate_array<float, 6> out{};
  float total{};
  usize at{};
  bool equal{};
  auto start = dev.stats();
  check(host::inner_product(ws, a, same, 0, total));
  require_true(total == 30 && dev.stats().uploaded_bytes - start.uploaded_bytes == 4 * sizeof(float) && !ws.y.size());
  start = dev.stats();
  check(host::transform<"x+y">(ws, same, a, out));
  for ( usize i = 0; i < 4; ++i ) require_true(out[i] == 2 * a[i]);
  check(host::search(ws, a, prefix, at));
  require_true(at == 0);
  check(host::merge(ws, prefix, a, out));
  require_true(out[0] == 1 && out[1] == 1 && out[2] == 2 && out[3] == 2 && out[4] == 3 && out[5] == 4);
  require_true(dev.stats().uploaded_bytes - start.uploaded_bytes == 12 * sizeof(float) && !ws.y.size());
  check(host::search(ws, a, shifted, at));
  require_true(at == 1);
  check(host::inner_product(ws, prefix, shifted, 0, total));
  require_true(total == 8);
  start = dev.stats();
  a[1] = __builtin_nanf("");
  check(host::equal(ws, a, same, equal));
  check(host::mismatch(ws, same, a, at));
  require_true(!equal && at == 1 && dev.stats().uploaded_bytes - start.uploaded_bytes == 8 * sizeof(float));
  require_true(host::transform<"x+y">(ws, same, prefix, out) == cl::invalid_value);
  host::workspace<usize> indices(dev);
  micron::aggregate_array<usize, 3> words{ 9, 8, 7 };
  micron::raw_slice<usize> part(words.begin(), 2);
  check(host::search(indices, part, words, words[0]));
  check(host::search_n(indices, words, 0, 7, words[1]));
  require_true(words[0] == 2 && words[1] == 0 && words[2] == 7);
  sb::end_test_case();
}

void
completion(cl::device &dev)
{
  sb::test_case("synchronous wrappers publish counts only after all uploads complete");
  host::workspace<usize> ws(dev);
  micron::aggregate_array<usize, 3> input{ 5, 5, 7 };
  micron::aggregate_array<usize, 4> output{ 9, 9, 9, 9 };
  const auto before = dev.stats();
  require_true(host::unique(ws, input, output, output[0]) == cl::copy_overlap);
  require_true(host::filter<predicate::gt>(ws, input, output, 0, output[1]) == cl::copy_overlap);
  require_true(host::where<predicate::gt>(ws, input, output, 0, output[2]) == cl::copy_overlap);
  require_true(ws.reserve(ws.y, 3, 2) == cl::invalid_value);
  require_true(ws.reserve(ws.y, gpu::max_count + 1, 0) == cl::invalid_value);
  require_true(dev.stats().uploaded_bytes == before.uploaded_bytes && dev.stats().dispatches == before.dispatches);
  for ( usize v : output ) require_true(v == 9);
  check(host::unique(ws, input, output, output[3]));
  require_true(output[0] == 5 && output[1] == 7 && output[2] == 9 && output[3] == 2);
  check(host::filter<predicate::gt>(ws, input, output, 0, input[0]));
  require_true(input[0] == 3 && output[0] == 5 && output[1] == 5 && output[2] == 7);
  check(host::scanl(ws, input, output, 1));
  require_true(output[0] == 1 && output[1] == 4 && output[2] == 9 && output[3] == 16);
  check(host::count(ws, input, 5, input[1]));
  require_true(input[1] == 1);
  host::__uploads pending;
  check(ws.__upload(ws.x, input, pending.first));
  check(ws.__upload(ws.y, output, pending.second));
  require_true(pending.first.valid() && pending.second.valid());
  require_true(pending.finish(cl::invalid_value) == cl::invalid_value);
  require_true(!pending.first.valid() && !pending.second.valid());
  check(pending.finish());

  // NOTE: a failing first event must still drain the second and retain the original status
  struct event {
    bool active{ true };
    i32 status{};
    usize waits{};

    bool
    valid() const
    {
      return active;
    }

    i32
    wait()
    {
      ++waits;
      return status;
    }

    void
    reset()
    {
      active = false;
    }
  };

  host::__pending_uploads<event> pair;
  pair.first.status = cl::invalid_operation;
  pair.second.status = cl::invalid_event;
  require_true(pair.finish() == cl::invalid_operation);
  require_true(pair.first.waits == 1 && pair.second.waits == 1);
  pair.second.active = true;
  require_true(pair.finish() == cl::invalid_event);
  require_true(pair.first.waits == 1 && pair.second.waits == 2);
  sb::end_test_case();
}

int
main()
{
  cl::device dev;
  open_device(dev);
  queries(dev);
  completion(dev);
  capacities(dev);
  shared_inputs(dev);
  containers(dev);
  math_ops(dev);
  return 1;
}
