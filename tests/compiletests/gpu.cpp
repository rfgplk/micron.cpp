//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/algorithm/gpu/algorithm.hpp"
#include "../../src/parallel/gpu/algo.hpp"

namespace gpu = micron::parallel::gpu;
namespace host = micron::gpu;

template<class T, usize W>
concept has_plan = requires { typename gpu::plan<T, W>; };

template<class T, usize W>
concept has_workspace = requires { typename host::workspace<T, W>; };

static_assert(has_plan<u32, 2> && has_plan<float, 256> && has_plan<i64, 64>);
static_assert(!has_plan<u32, 0> && !has_plan<int, 3> && !has_plan<float, 512>);
static_assert(!has_plan<bool, 128> && !has_plan<u32 *, 128>);
static_assert(has_workspace<float, 2> && has_workspace<u32, 256>);
static_assert(!has_workspace<u32, 0> && !has_workspace<i64, 31> && !has_workspace<float, 512>);
static_assert(!micron::is_copy_constructible_v<host::workspace<i32>>);
static_assert(!micron::is_copy_constructible_v<gpu::buffer<u64>>);
static_assert(gpu::plan<float>::width == 128);

template<class P, class N> struct host_view {
  P begin() const;
  N size() const;
};

template<class C>
concept valid_source = requires(host::workspace<u32> &ws, const C &c, u64 &sum) { host::sum(ws, c, sum); };

template<class C>
concept valid_destination = requires(host::workspace<u32> &ws, C &c) { host::iota(ws, c); };

static_assert(valid_source<host_view<const u32 *, usize>> && !valid_destination<host_view<const u32 *, usize>>);
static_assert(valid_source<host_view<u32 *, int>> && valid_destination<host_view<u32 *, int>>);
static_assert(!valid_source<host_view<void *, usize>> && !valid_destination<host_view<void *, usize>>);
static_assert(!valid_source<host_view<u32 *, float>> && !valid_destination<host_view<u32 *, double>>);

template<class T>
concept has_sqrt = requires(gpu::plan<T> &p, gpu::buffer<T> &x) { gpu::sqrt(p, x, 1); };

static_assert(has_sqrt<float> && !has_sqrt<i32>);
static_assert(requires(host::workspace<u32> &ws, micron::aggregate_array<u32, 8> &c, u64 &total) {
  host::transform<"x * a + b">(ws, c, c, 2, 1);
  host::sum(ws, c, total);
  host::stable(ws, c);
});

constexpr auto &kernel = gpu::__source<u32, 32, gpu::__transform_source<"x * a + b", 1>>;
static_assert(kernel[10] == '3' && kernel[11] == '2' && kernel[12] == '\n');

static_assert(gpu::__sets::fits<i32>(32, 99));
static_assert(!gpu::__sets::fits<u64>(~usize{}, 1));
static_assert(!gpu::__sets::fits<u32>(gpu::max_count, 1));
static_assert(gpu::__sets::fits<u64>(gpu::max_count - 1, 1) == (sizeof(usize) > 4));

template<class R>
concept set_count = requires(gpu::plan<float> &p, gpu::buffer<float> &a, gpu::buffer<float> &b, gpu::buffer<float> &out, R &count) {
  gpu::set_intersection(p, a, b, out, 1, 1, count);
  gpu::partition<gpu::predicate::lt>(p, a, out, 1, 0, count);
  gpu::partition_point<gpu::predicate::lt>(p, out, 1, 0, count);
};
template<class R>
concept permutation_flag = requires(gpu::plan<i32> &p, gpu::buffer<i32> &x, R &flag) {
  gpu::next_permutation(p, x, 1, flag);
  gpu::prev_permutation(p, x, 1, flag);
};
static_assert(permutation_flag<bool> && permutation_flag<gpu::buffer<u32>> && !permutation_flag<usize>);
static_assert(set_count<usize> && set_count<gpu::buffer<u32>> && !set_count<gpu::buffer<i32>> && !set_count<bool>);
static_assert(requires(gpu::plan<i64> &p, gpu::buffer<i64> &x, gpu::buffer<i64> &y, i64 &value) {
  gpu::top_k(p, x, y, 4, 2);
  gpu::partial_sort_copy(p, x, y, 4, 2);
  gpu::quickselect(p, x, 4, 2, value);
});
static_assert(requires(host::workspace<u32> &ws, micron::aggregate_array<u32, 8> &x, usize &count) {
  host::set_difference(ws, x, x, x, count);
  host::nth_element(ws, x, 0);
});

template<class T>
concept bit_reducible = requires(gpu::plan<T> &p, gpu::buffer<T> &x, T &v) {
  gpu::reduce<gpu::binary_op::bit_xor>(p, x, 1, 0, v);
  gpu::inclusive_scan<gpu::binary_op::bit_or>(p, x, x, 1, 0);
};
static_assert(bit_reducible<u64> && !bit_reducible<float>);
static_assert(requires(gpu::plan<i32> &p, gpu::buffer<i32> &x, gpu::buffer<u32> &heads, i32 &v) {
  gpu::transform_reduce<"x", gpu::binary_op::multiply>(p, x, 1, 1, v);
  gpu::transform_reduce<"x^y", gpu::binary_op::bit_and>(p, x, x, 1, -1, x);
  gpu::exclusive_scan<gpu::binary_op::maximum>(p, x, x, 1, 0);
  gpu::segmented_exclusive_scan<gpu::binary_op::minimum>(p, x, heads, x, 1, 0);
  gpu::segmented_inclusive_scan<gpu::binary_op::add>(p, x, heads, x, 1);
});

int
main()
{
  return 1;
}
