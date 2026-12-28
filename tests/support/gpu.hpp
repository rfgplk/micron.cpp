//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../snowball/snowball.hpp"
#include <micron/parallel/gpu/engine.hpp>
#include <micron/vector/vector.hpp>

namespace gpu = micron::parallel::gpu;
namespace cl = micron::cl;
using sb::require_true;

extern "C" const char *
__asan_default_options()
{
  return "exitcode=77:detect_leaks=0";
}

extern "C" const char *
__ubsan_default_options()
{
  return "exitcode=77:halt_on_error=1";
}

inline void
check(i32 status)
{
  if ( status ) sb::print("opencl error ", status);
  require_true(!status);
}

inline void
open_device(cl::device &dev)
{
  for ( u32 j = 0;; ++j ) {
    cl::device_info info{};
    check(cl::query_device(j, info));
    if ( !info.available || !info.compiler || !info.supports_1_2() ) continue;
#ifdef MICRON_TEST_GPU
    if ( !info.adapter.gpu ) continue;
#endif
    sb::print(info.adapter.name.data(), " gpu ", static_cast<u32>(info.adapter.gpu));
    check(dev.open(j));
    return;
  }
}

[[nodiscard]] inline bool
is_cpu_device(const cl::device &dev)
{
  cl::api::cl_device_type type{};
  check(cl::api::clGetDeviceInfo(dev.native_device(), cl::api::value::cl_device_type, sizeof(type), &type, nullptr));
  return (type & cl::api::value::cl_device_type_cpu) && !(type & cl::api::value::cl_device_type_gpu);
}
