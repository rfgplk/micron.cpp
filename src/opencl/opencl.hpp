//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "device.hpp"

namespace micron::cl
{
class compute_plan
{
  __api::context *ctx{};
  __api::queue *q{};
  __api::program *code{};
  __api::kernel *fn{};
  micron::aggregate_array<__api::buffer *, 4> buffers{};
  compute_grid grid{};
  bool ready{};

  bool
  valid(u32 slot, usize bytes, usize offset) const noexcept
  {
    return ready && slot < buffers.size() && bytes && offset <= grid.bytes[slot] && bytes <= grid.bytes[slot] - offset;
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
    u32 n = shape.count();
    if ( ctx || !source || !entry || !n || shape.groups > micron::numeric_limits<usize>::max() / shape.local ) return false;
    if ( !__prepare(index, source, entry, shape, n) ) {
      reset();
      return false;
    }
    return true;
  }

private:
  bool
  __prepare(u32 index, const char *source, const char *entry, const compute_grid &shape, u32 n) noexcept
  {
    using namespace __api;
    compute_adapter info{};
    platform *parent{};
    __api::device *dev{};
    if ( find(index, info, parent, dev) || open_queue(parent, dev, false, ctx, q) ) return false;
    i32 e{};
    code = clCreateProgramWithSource(ctx, 1, &source, nullptr, &e);
    if ( !code || e || clBuildProgram(code, 1, &dev, nullptr, nullptr, nullptr) ) return false;
    fn = clCreateKernel(code, entry, &e);
    if ( !fn || e ) return false;
    usize group_limit{};
    micron::aggregate_array<usize, 3> required{};
    micron::aggregate_array<usize, 16> axis_limits{};
    u32 axes{}, args{};
    if ( kernel_shape(fn, dev, args, group_limit, required) || args != n || shape.local > group_limit
         || (required[0] && (required[0] != shape.local || required[1] != 1 || required[2] != 1)) || property(dev, dimensions, axes)
         || !axes || axes > axis_limits.size() || property(dev, item_sizes, axis_limits) || shape.local > axis_limits[0] )
      return false;
    for ( u32 i = 0; i < n; ++i ) {
      buffers[i] = clCreateBuffer(ctx, api::value::cl_mem_read_write, shape.bytes[i], nullptr, &e);
      if ( !buffers[i] || e || clSetKernelArg(fn, i, sizeof(buffers[i]), &buffers[i]) ) return false;
    }
    grid = shape;
    ready = true;
    return true;
  }

public:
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
};      // namespace micron::cl
