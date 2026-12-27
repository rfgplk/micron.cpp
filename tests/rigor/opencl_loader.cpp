//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include <micron/gfx/opencl.hpp>
#include <micron/parallel/device.hpp>

#include "../snowball/snowball.hpp"

struct _cl_platform_id { };

struct _cl_device_id { };

struct _cl_context { };

struct _cl_command_queue { };

struct _cl_program { };

struct _cl_kernel { };

struct _cl_mem { };

namespace cl = micron::gfx::opencl;
namespace api = cl::__api;
using namespace micron::parallel;
using sb::require_true;
static_assert(!device_element<volatile u32> && !device_element<const u32> && !device_element<void *> && device_element<f32>);
static_assert(cl::scalar<f32> && cl::scalar<u64> && !cl::scalar<bool> && !cl::scalar<u32 *>);
static_assert(!kernel_argument<cl::kernel<>, u32 *> && kernel_argument<cl::kernel<>, cl::buffer>);
static_assert(!cl::device_info{ .version = "OpenCL 1.1 example" }.supports_1_2());
static_assert(cl::device_info{ .version = "OpenCL 1.2 example" }.supports_1_2());

namespace micron::gfx::opencl::__api
{
static platform platforms[2];
static device adapter;
static context ctx;
static queue commands;
static program code;
static kernel fn;
static buffer memory;
static i32 set_error{}, queue_error{};
static bool all_failed{};
static u32 contexts{}, queues{}, programs{}, kernels{}, references{}, enqueues{}, waits{};

extern "C" {
i32
clGetPlatformIDs(u32, platform **out, u32 *n)
{
  *n = 2;
  out[0] = &platforms[0];
  out[1] = &platforms[1];
  return 0;
}

i32
clGetDeviceIDs(platform *p, u64, u32, device **out, u32 *n)
{
  if ( p == &platforms[0] || all_failed ) return out_of_resources;
  *n = 1;
  *out = &adapter;
  return 0;
}

i32
clGetDeviceInfo(device *, u32 key, usize, void *out, usize *)
{
  switch ( key ) {
  case device_version: {
    constexpr char version[] = "OpenCL 1.2";
    for ( usize j = 0; j < sizeof(version); ++j ) static_cast<char *>(out)[j] = version[j];
    break;
  }
  case available:
  case compiler:
  case compute_units:
    *static_cast<u32 *>(out) = 1;
    break;
  case address_bits:
    *static_cast<u32 *>(out) = 32;
    break;
  case dimensions:
    *static_cast<u32 *>(out) = 3;
    break;
  case group_size:
  case item_sizes:
    *static_cast<usize *>(out) = 64;
    break;
  case allocation_size:
    *static_cast<u64 *>(out) = 256;
    break;
  case double_fp:
  case half_fp:
  case integer_dot:
    return invalid_value;
  }
  return 0;
}

context *
clCreateContext(const intptr_t *, u32, device *const *, void (*)(const char *, const void *, usize, void *), void *, i32 *error)
{
  *error = 0;
  ++contexts;
  return &ctx;
}

queue *
clCreateCommandQueue(context *, device *, u64, i32 *error)
{
  *error = queue_error;
  if ( *error ) return nullptr;
  ++queues;
  return &commands;
}

program *
clCreateProgramWithSource(context *, u32, const char **, const usize *, i32 *error)
{
  *error = 0;
  ++programs;
  return &code;
}

i32
clBuildProgram(program *, u32, device *const *, const char *, void (*)(program *, void *), void *)
{
  return 0;
}

buffer *
clCreateBuffer(context *, u64, usize, void *, i32 *error)
{
  *error = 0;
  ++references;
  return &memory;
}

kernel *
clCreateKernel(program *, const char *, i32 *error)
{
  *error = 0;
  ++kernels;
  return &fn;
}

i32
clGetKernelInfo(kernel *, u32, usize, void *out, usize *)
{
  *static_cast<u32 *>(out) = 1;
  return 0;
}

i32
clGetKernelWorkGroupInfo(kernel *, device *, u32 key, usize, void *out, usize *)
{
  if ( key == kernel_group_size ) *static_cast<usize *>(out) = 8;
  return 0;
}

i32
clSetKernelArg(kernel *, u32, usize, const void *)
{
  return set_error;
}

i32
clEnqueueNDRangeKernel(queue *, kernel *, u32, const usize *, const usize *, const usize *, u32, event *const *, event **)
{
  ++enqueues;
  return 0;
}

i32
clFinish(queue *)
{
  ++waits;
  return 0;
}

i32
clRetainMemObject(buffer *)
{
  ++references;
  return 0;
}

i32
clReleaseMemObject(buffer *)
{
  --references;
  return 0;
}

i32
clReleaseKernel(kernel *)
{
  --kernels;
  return 0;
}

i32
clReleaseProgram(program *)
{
  --programs;
  return 0;
}

i32
clReleaseCommandQueue(queue *)
{
  --queues;
  return 0;
}

i32
clReleaseContext(context *)
{
  --contexts;
  return 0;
}
}
}      // namespace micron::gfx::opencl::__api

int
main()
{
  sb::test_case("queue rollback and retained arguments");
  cl::device_info info{};
  api::all_failed = true;
  require_true(cl::query_device(0, info) == cl::out_of_resources);
  api::all_failed = false;
  require_true(!cl::query_device(0, info) && cl::query_device(1, info) == cl::device_not_found);
  cl::device dev;
  api::queue_error = cl::out_of_resources;
  require_true(dev.open(0) == cl::out_of_resources && !api::contexts && !dev.ready());
  api::queue_error = 0;
  require_true(!dev.open(0) && api::contexts == 1 && api::queues == 1);
  cl::program p;
  cl::buffer data;
  require_true(!dev.build(p, "test"));
  require_true(dev.allocate(data, 257) == cl::invalid_buffer_size);
  require_true(!dev.allocate(data, 256));
  device_sequence<cl::device, 2> work;
  constexpr micron::gfx::compute_range range{ 1, { 64 }, { 8 } };
  require_true(work.append(dev, p, "f", { 1, { 64 }, { 16 } }, data) == cl::invalid_group_size);
  require_true(!work.size() && !api::kernels && api::references == 1);
  require_true(!work.append(dev, p, "f", range, data));
  require_true(!work.append(dev, p, "g", range, data));
  require_true(api::kernels == 2 && api::references == 3);
  api::set_error = cl::invalid_arg_size;
  require_true(work.set(1, 0, data) == api::set_error && work.ready());
  for ( i32 error : { cl::out_of_host_memory, cl::out_of_resources } ) {
    api::set_error = error;
    require_true(work.set(1, 0, data) == error && !work.ready() && api::references == 3);
    require_true(work.enqueue(dev) && !api::enqueues);
    require_true(work.append(dev, p, "extra", range, data) == cl::invalid_operation);
    api::set_error = 0;
    require_true(!work.set(1, 0, data) && work.ready() && api::references == 3);
  }
  data.reset();
  p.reset();
  require_true(api::references == 2);
  const auto before = abc::stats();
  for ( u32 j = 0; j < 80; ++j ) require_true(!work.enqueue(dev));
  const auto after = abc::stats();
  require_true(before.enabled && before.alloc_requests == after.alloc_requests && before.dealloc_requests == after.dealloc_requests);
  require_true(!api::waits && api::enqueues == 160 && dev.stats().dispatches == api::enqueues);
  work.reset();
  dev.reset();
  require_true(!api::contexts && !api::queues && !api::programs && !api::kernels && !api::references && api::waits == 1);
  sb::end_test_case();
  return 1;
}
