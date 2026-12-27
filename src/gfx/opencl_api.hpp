//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "compute.hpp"

struct _cl_platform_id;
struct _cl_device_id;
struct _cl_context;
struct _cl_command_queue;
struct _cl_program;
struct _cl_kernel;
struct _cl_mem;
struct _cl_event;

namespace micron::gfx::opencl
{
inline constexpr i32 device_not_found = -1, device_not_available = -2, compiler_not_available = -3, out_of_resources = -5,
                     out_of_host_memory = -6;
inline constexpr i32 profiling_unavailable = -7, copy_overlap = -8, build_failure = -11;
inline constexpr i32 invalid_value = -30, invalid_context = -34, invalid_queue_properties = -35, invalid_queue = -36;
inline constexpr i32 invalid_buffer = -38, invalid_program = -44, invalid_kernel = -48, invalid_arg_index = -49;
inline constexpr i32 invalid_arg_size = -51, invalid_kernel_args = -52, invalid_group_size = -54;
inline constexpr i32 invalid_event = -58, invalid_operation = -59, invalid_buffer_size = -61;

struct device_info {
  compute_adapter adapter{};
  compute_limits limits{};
  char vendor[256]{}, driver[256]{}, version[256]{};
  bool available{}, compiler{};

  [[nodiscard]] constexpr bool
  supports_1_2() const noexcept
  {
    constexpr char prefix[] = "OpenCL ";
    constexpr usize start = sizeof(prefix) - 1;
    for ( usize i = 0; i < start; ++i )
      if ( version[i] != prefix[i] ) return false;
    const char major = version[start], minor = version[start + 2];
    if ( version[start + 1] != '.' || minor < '0' || minor > '9' ) return false;
    return (major >= '2' && major <= '9') || (major == '1' && minor >= '2');
  }
};

namespace __api
{
using platform = ::_cl_platform_id;
using device = ::_cl_device_id;
using context = ::_cl_context;
using queue = ::_cl_command_queue;
using program = ::_cl_program;
using kernel = ::_cl_kernel;
using buffer = ::_cl_mem;
using event = ::_cl_event;
extern "C" {
i32 clGetPlatformIDs(u32, platform **, u32 *);
i32 clGetDeviceIDs(platform *, u64, u32, device **, u32 *);
i32 clGetDeviceInfo(device *, u32, usize, void *, usize *);
context *clCreateContext(const intptr_t *, u32, device *const *, void (*)(const char *, const void *, usize, void *), void *, i32 *);
queue *clCreateCommandQueue(context *, device *, u64, i32 *);
program *clCreateProgramWithSource(context *, u32, const char **, const usize *, i32 *);
i32 clBuildProgram(program *, u32, device *const *, const char *, void (*)(program *, void *), void *);
kernel *clCreateKernel(program *, const char *, i32 *);
buffer *clCreateBuffer(context *, u64, usize, void *, i32 *);
i32 clGetProgramBuildInfo(program *, device *, u32, usize, void *, usize *);
i32 clGetKernelInfo(kernel *, u32, usize, void *, usize *);
i32 clGetKernelWorkGroupInfo(kernel *, device *, u32, usize, void *, usize *);
i32 clSetKernelArg(kernel *, u32, usize, const void *);
i32 clEnqueueWriteBuffer(queue *, buffer *, u32, usize, usize, const void *, u32, event *const *, event **);
i32 clEnqueueReadBuffer(queue *, buffer *, u32, usize, usize, void *, u32, event *const *, event **);
i32 clEnqueueCopyBuffer(queue *, buffer *, buffer *, usize, usize, usize, u32, event *const *, event **);
i32 clEnqueueFillBuffer(queue *, buffer *, const void *, usize, usize, usize, u32, event *const *, event **);
i32 clEnqueueNDRangeKernel(queue *, kernel *, u32, const usize *, const usize *, const usize *, u32, event *const *, event **);
i32 clGetEventInfo(event *, u32, usize, void *, usize *);
i32 clGetEventProfilingInfo(event *, u32, usize, void *, usize *);
i32 clWaitForEvents(u32, event *const *);
i32 clReleaseEvent(event *);
i32 clRetainMemObject(buffer *);
i32 clFlush(queue *);
i32 clFinish(queue *);
i32 clReleaseKernel(kernel *);
i32 clReleaseProgram(program *);
i32 clReleaseMemObject(buffer *);
i32 clReleaseCommandQueue(queue *);
i32 clReleaseContext(context *);
}

inline constexpr u32 device_type = 0x1000, compute_units = 0x1002, dimensions = 0x1003, group_size = 0x1004, item_sizes = 0x1005;
inline constexpr u32 address_bits = 0x100d, allocation_size = 0x1010, global_memory = 0x101f, local_memory_size = 0x1023;
inline constexpr u32 available = 0x1027, compiler = 0x1028, queue_properties = 0x102a, device_name = 0x102b, vendor = 0x102c;
inline constexpr u32 driver_version = 0x102d, device_version = 0x102f, double_fp = 0x1032, half_fp = 0x1033, integer_dot = 0x1073;
inline constexpr u32 context_platform = 0x1084, build_log = 0x1183, kernel_args = 0x1191, kernel_group_size = 0x11b0;
inline constexpr u32 required_group = 0x11b1, kernel_local_memory = 0x11b2, preferred_multiple = 0x11b3, execution_status = 0x11d3;
inline constexpr u32 start_time = 0x1282, end_time = 0x1283;
inline constexpr u64 profiling = 2;

template<class T>
inline i32
property(device *dev, u32 key, T &value) noexcept
{
  return clGetDeviceInfo(dev, key, sizeof(T), &value, nullptr);
}

inline i32
find(u32 index, compute_adapter &info, platform *&parent, device *&dev) noexcept
{
  info = {};
  parent = nullptr;
  dev = nullptr;
  platform *platforms[32]{};
  u32 count{};
  if ( i32 err = clGetPlatformIDs(32, platforms, &count) ) return err;
  i32 first_error{};
  bool enumerated{};
  for ( u32 j = 0; j < count && j < 32; ++j ) {
    device *devices[32]{};
    u32 n{};
    i32 err = clGetDeviceIDs(platforms[j], 0xffffffffu, 32, devices, &n);
    if ( err ) {
      if ( !first_error && err != device_not_found ) first_error = err;
      continue;
    }
    if ( !n ) continue;
    enumerated = true;
    if ( n > 32 ) n = 32;
    if ( index >= n ) {
      index -= n;
      continue;
    }
    u64 type{};
    if ( (err = property(devices[index], device_type, type)) || (err = property(devices[index], device_name, info.name)) ) return err;
    info.gpu = (type & 4) != 0;
    parent = platforms[j];
    dev = devices[index];
    return 0;
  }
  return !enumerated && first_error ? first_error : device_not_found;
}

inline i32
limits_for(device *dev, device_info &info) noexcept
{
  auto &limits = info.limits;
  u32 axes{}, online{}, source{};
  u64 queues{};
  i32 err{};
  if ( (err = property(dev, dimensions, axes)) || (err = property(dev, group_size, limits.group_size))
       || (err = property(dev, compute_units, limits.units)) || (err = property(dev, address_bits, limits.address_bits))
       || (err = property(dev, global_memory, limits.global_bytes)) || (err = property(dev, local_memory_size, limits.local_bytes))
       || (err = property(dev, allocation_size, limits.allocation_bytes)) || (err = property(dev, queue_properties, queues))
       || (err = property(dev, available, online)) || (err = property(dev, compiler, source)) || (err = property(dev, vendor, info.vendor))
       || (err = property(dev, driver_version, info.driver)) || (err = property(dev, device_version, info.version)) )
    return err;
  usize sizes[16]{};
  if ( !axes || axes > 16 ) return invalid_value;
  if ( (err = property(dev, item_sizes, sizes)) ) return err;
  for ( u32 i = 0; i < 3; ++i ) limits.item_sizes[i] = sizes[i];
  info.available = online != 0;
  info.compiler = source != 0;
  limits.profiling = (queues & profiling) != 0;
  u64 fp{}, dot{};
  limits.fp16 = !property(dev, half_fp, fp) && fp;
  limits.fp64 = !property(dev, double_fp, fp) && fp;
  if ( !property(dev, integer_dot, dot) ) {
    limits.dot_i8x4 = (dot & 2) != 0;
    limits.dot_i8x4_packed = (dot & 1) != 0;
  }
  return 0;
}

inline i32
kernel_shape(kernel *fn, device *dev, u32 &count, usize &limit, usize (&required)[3]) noexcept
{
  if ( i32 err = clGetKernelInfo(fn, kernel_args, sizeof(count), &count, nullptr) ) return err;
  if ( i32 err = clGetKernelWorkGroupInfo(fn, dev, kernel_group_size, sizeof(limit), &limit, nullptr) ) return err;
  return clGetKernelWorkGroupInfo(fn, dev, required_group, sizeof(required), required, nullptr);
}

inline i32
open_queue(platform *parent, device *dev, bool profile, context *&ctx, queue *&q) noexcept
{
  const intptr_t properties[]{ context_platform, reinterpret_cast<intptr_t>(parent), 0 };
  i32 err{};
  ctx = clCreateContext(properties, 1, &dev, nullptr, nullptr, &err);
  if ( err ) return err;
  q = clCreateCommandQueue(ctx, dev, profile ? profiling : 0, &err);
  if ( err ) {
    clReleaseContext(ctx);
    ctx = nullptr;
  }
  return err;
}
}      // namespace __api

[[nodiscard]] inline i32
query_device(u32 index, device_info &info) noexcept
{
  info = {};
  __api::platform *parent{};
  __api::device *dev{};
  if ( i32 err = __api::find(index, info.adapter, parent, dev) ) return err;
  return __api::limits_for(dev, info);
}

inline bool
compute_device(u32 index, compute_adapter &info) noexcept
{
  __api::platform *parent{};
  __api::device *dev{};
  return !__api::find(index, info, parent, dev);
}
}      // namespace micron::gfx::opencl
