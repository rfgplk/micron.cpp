//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "compute.hpp"

// linux opencl entry points used by the synchronous compute plan
namespace micron::gfx::opencl::__api
{
struct platform;
struct device;
struct context;
struct queue;
struct program;
struct kernel;
struct buffer;
struct event;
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
i32 clGetKernelWorkGroupInfo(kernel *, device *, u32, usize, void *, usize *);
i32 clSetKernelArg(kernel *, u32, usize, const void *);
i32 clEnqueueWriteBuffer(queue *, buffer *, u32, usize, usize, const void *, u32, event *const *, event **);
i32 clEnqueueReadBuffer(queue *, buffer *, u32, usize, usize, void *, u32, event *const *, event **);
i32 clEnqueueNDRangeKernel(queue *, kernel *, u32, const usize *, const usize *, const usize *, u32, event *const *, event **);
i32 clFinish(queue *);
i32 clReleaseKernel(kernel *);
i32 clReleaseProgram(program *);
i32 clReleaseMemObject(buffer *);
i32 clReleaseCommandQueue(queue *);
i32 clReleaseContext(context *);
}

inline device *
find(u32 index, compute_adapter &info, platform **owner = nullptr) noexcept
{
  info = {};
  platform *platforms[32]{};
  u32 count{};
  if ( clGetPlatformIDs(32, platforms, &count) ) return nullptr;
  for ( u32 j = 0; j < count && j < 32; ++j ) {
    device *devices[32]{};
    u32 n{};
    if ( clGetDeviceIDs(platforms[j], 0xffffffffu, 32, devices, &n) ) continue;
    if ( n > 32 ) n = 32;
    if ( index >= n ) {
      index -= n;
      continue;
    }
    auto d = devices[index];
    u64 type{};
    if ( clGetDeviceInfo(d, 0x1000, sizeof(type), &type, nullptr) || clGetDeviceInfo(d, 0x102b, sizeof(info.name), info.name, nullptr) )
      return nullptr;
    info.gpu = (type & 4) != 0;
    if ( owner ) *owner = platforms[j];
    return d;
  }
  return nullptr;
}
};      // namespace micron::gfx::opencl::__api

namespace micron::gfx::opencl
{
inline bool
compute_device(u32 index, compute_adapter &info) noexcept
{
  return __api::find(index, info) != nullptr;
}

class compute_plan
{
  __api::context *ctx{};
  __api::queue *q{};
  __api::program *code{};
  __api::kernel *fn{};
  __api::buffer *buffers[4]{};
  compute_grid grid{};
  bool ready{};

  bool
  valid(u32 slot, usize bytes, usize offset) const noexcept
  {
    return ready && slot < 4 && bytes && offset <= grid.bytes[slot] && bytes <= grid.bytes[slot] - offset;
  }

public:
  compute_plan() = default;
  compute_plan(const compute_plan &) = delete;
  compute_plan &operator=(const compute_plan &) = delete;

  ~compute_plan() { reset(); }

  void
  reset() noexcept
  {
    using namespace __api;
    if ( q ) clFinish(q);
    if ( fn ) clReleaseKernel(fn);
    for ( auto b : buffers )
      if ( b ) clReleaseMemObject(b);
    if ( code ) clReleaseProgram(code);
    if ( q ) clReleaseCommandQueue(q);
    if ( ctx ) clReleaseContext(ctx);
    for ( auto &b : buffers ) b = nullptr;
    ctx = nullptr;
    q = nullptr;
    code = nullptr;
    fn = nullptr;
    ready = false;
  }

  bool
  prepare(u32 index, const char *source, const char *entry, compute_grid shape) noexcept
  {
    using namespace __api;
    u32 n = shape.count();
    if ( ctx || !source || !entry || !n || shape.groups > usize(-1) / shape.local ) return false;
    compute_adapter info{};
    platform *parent{};
    auto dev = find(index, info, &parent);
    if ( !dev ) return false;
    i32 e{};
    const intptr_t properties[]{ 0x1084, reinterpret_cast<intptr_t>(parent), 0 };
    ctx = clCreateContext(properties, 1, &dev, nullptr, nullptr, &e);
    if ( !ctx || e ) return false;
    q = clCreateCommandQueue(ctx, dev, 0, &e);
    if ( !q || e ) return false;
    code = clCreateProgramWithSource(ctx, 1, &source, nullptr, &e);
    if ( !code || e || clBuildProgram(code, 1, &dev, nullptr, nullptr, nullptr) ) return false;
    fn = clCreateKernel(code, entry, &e);
    if ( !fn || e ) return false;
    usize group_limit{}, axis_limits[16]{};
    u32 dimensions{};
    if ( clGetKernelWorkGroupInfo(fn, dev, 0x11b0, sizeof(group_limit), &group_limit, nullptr) || shape.local > group_limit
         || clGetDeviceInfo(dev, 0x1003, sizeof(dimensions), &dimensions, nullptr) || !dimensions || dimensions > 16
         || clGetDeviceInfo(dev, 0x1005, dimensions * sizeof(usize), axis_limits, nullptr) || shape.local > axis_limits[0] )
      return false;
    for ( u32 i = 0; i < n; ++i ) {
      buffers[i] = clCreateBuffer(ctx, 1, shape.bytes[i], nullptr, &e);
      if ( !buffers[i] || e || clSetKernelArg(fn, i, sizeof(buffers[i]), &buffers[i]) ) return false;
    }
    grid = shape;
    ready = true;
    return true;
  }

  bool
  write(u32 slot, const void *src, usize bytes, usize offset = 0) noexcept
  {
    return src && valid(slot, bytes, offset)
           && __api::clEnqueueWriteBuffer(q, buffers[slot], 1, offset, bytes, src, 0, nullptr, nullptr) == 0;
  }

  bool
  read(u32 slot, void *dst, usize bytes, usize offset = 0) const noexcept
  {
    return dst && valid(slot, bytes, offset)
           && __api::clEnqueueReadBuffer(q, buffers[slot], 1, offset, bytes, dst, 0, nullptr, nullptr) == 0;
  }

  bool
  run() noexcept
  {
    if ( !ready ) return false;
    usize local = grid.local, global = local * grid.groups;
    ready = __api::clEnqueueNDRangeKernel(q, fn, 1, nullptr, &global, &local, 0, nullptr, nullptr) == 0 && __api::clFinish(q) == 0;
    return ready;
  }
};
};      // namespace micron::gfx::opencl
