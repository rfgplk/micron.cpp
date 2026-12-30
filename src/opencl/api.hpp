//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../gfx/compute.hpp"
#include "../memory/mman.hpp"
#include "registry.hpp"

namespace micron::cl
{
using gfx::buffer_access;
using gfx::compute_adapter;
using gfx::compute_grid;
using gfx::compute_limits;
using gfx::compute_name;
using gfx::compute_range;
using gfx::compute_stats;
using gfx::local_memory;

inline constexpr i32 device_not_found = api::value::cl_device_not_found;
inline constexpr i32 device_not_available = api::value::cl_device_not_available;
inline constexpr i32 compiler_not_available = api::value::cl_compiler_not_available;
inline constexpr i32 out_of_resources = api::value::cl_out_of_resources;
inline constexpr i32 out_of_host_memory = api::value::cl_out_of_host_memory;
inline constexpr i32 profiling_unavailable = api::value::cl_profiling_info_not_available;
inline constexpr i32 copy_overlap = api::value::cl_mem_copy_overlap;
inline constexpr i32 build_failure = api::value::cl_build_program_failure;
inline constexpr i32 invalid_value = api::value::cl_invalid_value;
inline constexpr i32 invalid_context = api::value::cl_invalid_context;
inline constexpr i32 invalid_queue_properties = api::value::cl_invalid_queue_properties;
inline constexpr i32 invalid_queue = api::value::cl_invalid_command_queue;
inline constexpr i32 invalid_buffer = api::value::cl_invalid_mem_object;
inline constexpr i32 invalid_program = api::value::cl_invalid_program;
inline constexpr i32 invalid_kernel = api::value::cl_invalid_kernel;
inline constexpr i32 invalid_arg_index = api::value::cl_invalid_arg_index;
inline constexpr i32 invalid_arg_size = api::value::cl_invalid_arg_size;
inline constexpr i32 invalid_kernel_args = api::value::cl_invalid_kernel_args;
inline constexpr i32 invalid_group_size = api::value::cl_invalid_work_group_size;
inline constexpr i32 invalid_event = api::value::cl_invalid_event;
inline constexpr i32 invalid_operation = api::value::cl_invalid_operation;
inline constexpr i32 invalid_buffer_size = api::value::cl_invalid_buffer_size;

struct device_info {
  compute_adapter adapter{};
  compute_limits limits{};
  compute_name vendor{}, driver{}, version{};
  bool available{}, compiler{};

  [[nodiscard]] constexpr bool
  supports_1_2() const noexcept
  {
    constexpr char prefix[] = "OpenCL ";
    constexpr usize start = sizeof(prefix) - 1;
    for ( usize i = 0; i < start; ++i )
      if ( version[i] != prefix[i] ) return false;
    usize pos = start;
    auto component = [&](u32 &number) {
      const usize first = pos;
      while ( pos < version.size() && version[pos] >= '0' && version[pos] <= '9' ) {
        if ( number < 2 ) number = number * 10 + (version[pos] - '0');
        ++pos;
      }
      return pos > first && pos < version.size();
    };
    u32 major{}, minor{};
    if ( !component(major) || version[pos++] != '.' || !component(minor) || (version[pos] && version[pos] != ' ') ) return false;
    return major >= 2 || (major == 1 && minor >= 2);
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
using namespace api;

inline constexpr u32 device_type = api::value::cl_device_type;
inline constexpr u32 compute_units = api::value::cl_device_max_compute_units;
inline constexpr u32 dimensions = api::value::cl_device_max_work_item_dimensions;
inline constexpr u32 group_size = api::value::cl_device_max_work_group_size;
inline constexpr u32 item_sizes = api::value::cl_device_max_work_item_sizes;
inline constexpr u32 address_bits = api::value::cl_device_address_bits;
inline constexpr u32 allocation_size = api::value::cl_device_max_mem_alloc_size;
inline constexpr u32 global_memory = api::value::cl_device_global_mem_size;
inline constexpr u32 local_memory_size = api::value::cl_device_local_mem_size;
inline constexpr u32 available = api::value::cl_device_available;
inline constexpr u32 compiler = api::value::cl_device_compiler_available;
inline constexpr u32 queue_properties = api::value::cl_device_queue_properties;
inline constexpr u32 device_name = api::value::cl_device_name;
inline constexpr u32 vendor = api::value::cl_device_vendor;
inline constexpr u32 driver_version = api::value::cl_driver_version;
inline constexpr u32 device_version = api::value::cl_device_version;
inline constexpr u32 double_fp = api::value::cl_device_double_fp_config;
inline constexpr u32 half_fp = api::value::cl_device_half_fp_config;
inline constexpr u32 integer_dot = api::value::cl_device_integer_dot_product_capabilities;
inline constexpr u32 context_platform = api::value::cl_context_platform;
inline constexpr u32 build_log = api::value::cl_program_build_log;
inline constexpr u32 kernel_args = api::value::cl_kernel_num_args;
inline constexpr u32 kernel_group_size = api::value::cl_kernel_work_group_size;
inline constexpr u32 required_group = api::value::cl_kernel_compile_work_group_size;
inline constexpr u32 kernel_local_memory = api::value::cl_kernel_local_mem_size;
inline constexpr u32 preferred_multiple = api::value::cl_kernel_preferred_work_group_size_multiple;
inline constexpr u32 execution_status = api::value::cl_event_command_execution_status;
inline constexpr u32 start_time = api::value::cl_profiling_command_start;
inline constexpr u32 end_time = api::value::cl_profiling_command_end;
inline constexpr u64 profiling = api::value::cl_queue_profiling_enable;

template<class T>
  requires micron::is_scalar_v<T>
inline i32
property(device *dev, u32 key, T &value) noexcept
{
  usize bytes{};
  if ( i32 err = clGetDeviceInfo(dev, key, sizeof(T), &value, &bytes) ) return err;
  return bytes == sizeof(T) ? 0 : invalid_value;
}

// OpenCL requires room for an entire result, even if the caller only needs
// the first three axis limits or the beginning of a vendor string.
template<class T, usize N>
inline i32
property(device *dev, u32 key, micron::aggregate_array<T, N> &value, usize count = N) noexcept
{
  constexpr bool text = micron::is_same_v<T, char>;
  constexpr usize capacity = N * sizeof(T);
  usize bytes{};
  if constexpr ( text ) {
    i32 err = clGetDeviceInfo(dev, key, capacity, value.data(), &bytes);
    if ( !err ) return bytes && bytes <= capacity && !value[bytes - 1] ? 0 : invalid_value;
    if ( err != invalid_value ) return err;
    if ( (err = clGetDeviceInfo(dev, key, 0, nullptr, &count)) ) return err;
    if ( count <= N ) return invalid_value;
  } else {
    if ( count < N || count > micron::numeric_limits<usize>::max() / sizeof(T) ) return invalid_value;
    if ( count == N ) {
      if ( i32 err = clGetDeviceInfo(dev, key, capacity, value.data(), &bytes) ) return err;
      return bytes == capacity ? 0 : invalid_value;
    }
  }
  const usize size = count * sizeof(T);
  auto *storage = micron::mmap(nullptr, size, micron::prot_read | micron::prot_write, micron::map_private | micron::map_anonymous, -1, 0);
  if ( !storage || micron::mmap_failed(storage) ) return out_of_host_memory;
  i32 err = clGetDeviceInfo(dev, key, size, storage, &bytes);
  if ( !err ) {
    if ( bytes != size || (text && reinterpret_cast<const char *>(storage)[size - 1]) )
      err = invalid_value;
    else {
      __builtin_memcpy(value.data(), storage, capacity);
      if constexpr ( text ) value[N - 1] = 0;
    }
  }
  micron::munmap(storage, size);
  return err;
}

inline i32
item_limits(device *dev, micron::aggregate_array<usize, 3> &limits) noexcept
{
  u32 axes{};
  if ( i32 err = property(dev, dimensions, axes) ) return err;
  return property(dev, item_sizes, limits, axes);
}

inline i32
find(u32 index, compute_adapter &info, platform *&parent, device *&dev) noexcept
{
  info = {};
  parent = nullptr;
  dev = nullptr;
  micron::aggregate_array<platform *, 32> platforms{};
  u32 count{};
  if ( i32 err = clGetPlatformIDs(platforms.size(), platforms.data(), &count) ) return err;
  i32 first_error{};
  bool enumerated{};
  for ( u32 j = 0; j < count && j < platforms.size(); ++j ) {
    micron::aggregate_array<device *, 32> devices{};
    u32 n{};
    i32 err = clGetDeviceIDs(platforms[j], api::value::cl_device_type_all, devices.size(), devices.data(), &n);
    if ( err ) {
      if ( !first_error && err != device_not_found ) first_error = err;
      continue;
    }
    if ( !n ) continue;
    enumerated = true;
    if ( n > devices.size() ) n = devices.size();
    if ( index >= n ) {
      index -= n;
      continue;
    }
    u64 type{};
    if ( (err = property(devices[index], device_type, type)) || (err = property(devices[index], device_name, info.name)) ) return err;
    info.gpu = (type & api::value::cl_device_type_gpu) != 0;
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
  u32 online{}, source{};
  u64 queues{};
  i32 err{};
  if ( (err = item_limits(dev, limits.item_sizes)) || (err = property(dev, group_size, limits.group_size))
       || (err = property(dev, compute_units, limits.units)) || (err = property(dev, address_bits, limits.address_bits))
       || (err = property(dev, global_memory, limits.global_bytes)) || (err = property(dev, local_memory_size, limits.local_bytes))
       || (err = property(dev, allocation_size, limits.allocation_bytes)) || (err = property(dev, queue_properties, queues))
       || (err = property(dev, available, online)) || (err = property(dev, compiler, source)) || (err = property(dev, vendor, info.vendor))
       || (err = property(dev, driver_version, info.driver)) || (err = property(dev, device_version, info.version)) )
    return err;
  if ( limits.address_bits != 32 && limits.address_bits != 64 ) return invalid_value;
  info.available = online != 0;
  info.compiler = source != 0;
  limits.profiling = (queues & profiling) != 0;
  u64 half{}, full{}, dot{};
  limits.fp16 = !property(dev, half_fp, half) && half;
  limits.fp64 = !property(dev, double_fp, full) && full;
  if ( property(dev, integer_dot, dot) ) dot = 0;
  limits.dot_i8x4 = (dot & api::value::cl_device_integer_dot_product_input_4x8bit) != 0;
  limits.dot_i8x4_packed = (dot & api::value::cl_device_integer_dot_product_input_4x8bit_packed) != 0;
  return 0;
}

inline i32
kernel_shape(kernel *fn, device *dev, u32 &count, usize &limit, micron::aggregate_array<usize, 3> &required) noexcept
{
  if ( i32 err = clGetKernelInfo(fn, kernel_args, sizeof(count), &count, nullptr) ) return err;
  if ( i32 err = clGetKernelWorkGroupInfo(fn, dev, kernel_group_size, sizeof(limit), &limit, nullptr) ) return err;
  return clGetKernelWorkGroupInfo(fn, dev, required_group, required.size() * sizeof(usize), required.data(), nullptr);
}

inline i32
argument_address(kernel *fn, u32 index, cl_kernel_arg_address_qualifier &address) noexcept
{
  i32 err = clGetKernelArgInfo(fn, index, value::cl_kernel_arg_address_qualifier, sizeof(address), &address, nullptr);
  if ( err == value::cl_kernel_arg_info_not_available || err == invalid_operation || err == invalid_value ) {
    address = 0;
    return 0;
  }
  return err;
}

inline i32
open_queue(platform *parent, device *dev, bool profile, context *&ctx, queue *&q) noexcept
{
  const micron::aggregate_array<intptr_t, 3> properties{ context_platform, reinterpret_cast<intptr_t>(parent), 0 };
  i32 err{};
  auto *pending_context = clCreateContext(properties.data(), 1, &dev, nullptr, nullptr, &err);
  if ( err || !pending_context ) return err ? err : out_of_resources;
  auto *commands = clCreateCommandQueue(pending_context, dev, profile ? profiling : 0, &err);
  if ( err || !commands ) {
    clReleaseContext(pending_context);
    return err ? err : out_of_resources;
  }
  ctx = pending_context;
  q = commands;
  return 0;
}
}      // namespace __api

[[nodiscard]] inline i32
query_device(u32 index, device_info &info) noexcept
{
  info = {};
  __api::platform *parent{};
  __api::device *dev{};
  i32 err = __api::find(index, info.adapter, parent, dev);
  if ( !err ) err = __api::limits_for(dev, info);
  if ( err ) info = {};
  return err;
}

inline bool
compute_device(u32 index, compute_adapter &info) noexcept
{
  __api::platform *parent{};
  __api::device *dev{};
  if ( !__api::find(index, info, parent, dev) ) return true;
  info = {};
  return false;
}
}      // namespace micron::cl
