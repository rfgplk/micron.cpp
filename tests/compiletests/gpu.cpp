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

static_assert(has_plan<u32, 2> && has_plan<float, 256> && has_plan<i64, 64>);
static_assert(!has_plan<u32, 0> && !has_plan<int, 3> && !has_plan<float, 512>);
static_assert(!has_plan<bool, 128> && !has_plan<u32 *, 128>);
static_assert(!micron::is_copy_constructible_v<host::workspace<i32>>);
static_assert(!micron::is_copy_constructible_v<gpu::buffer<u64>>);
static_assert(gpu::plan<float>::width == 128);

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

int
main()
{
  return 1;
}
