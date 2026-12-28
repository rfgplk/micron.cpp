//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "gpu_math.hpp"

namespace gpu_math
{
template<class Fn>
int
benchmark(Fn fn)
{
  micron::cl::device dev;
  for ( u32 j = 0;; ++j ) {
    micron::cl::device_info info{};
    gpu_math::check(micron::cl::query_device(j, info));
    if ( !info.adapter.gpu || !info.compiler || !info.available || !info.supports_1_2() ) continue;
    gpu_math::check(dev.open(j));
    break;
  }
  gpu_math::println(R"({"device":")", dev.info().adapter.name.data(), R"(","driver":")", dev.info().driver.data(),
                    R"(","width":128,"samples":)", gpu_math::samples, ",");
  gpu_math::println(
      R"("columns":["operation","type","m","n","k","ops","first_ns","min_ns","median_ns","p90_ns","kernels","upload_bytes","download_bytes","copy_bytes","fill_bytes","allocations","blocking_calls"],"rows":[)");
  fn(dev);
  gpu_math::println("]}");
  return 0;
}
}      // namespace gpu_math
