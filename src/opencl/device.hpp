//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "extensions.hpp"

namespace micron::cl
{
template<class T>
concept scalar = micron::is_arithmetic_v<T> && !micron::is_same_v<micron::remove_cv_t<T>, bool>
                 && (sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 || sizeof(T) == 8);

class device;
template<u32 Capacity = 16> class kernel;

class buffer
{
  friend class device;
  template<u32> friend class kernel;
  __api::context *__ctx{};
  __api::buffer *__mem{};
  usize __bytes{};
  buffer_access __access{};

public:
  buffer() = default;
  buffer(const buffer &) = delete;
  buffer &operator=(const buffer &) = delete;

  ~buffer() { reset(); }

  [[nodiscard]] api::cl_mem
  native_handle() const noexcept
  {
    return __mem;
  }

  [[nodiscard]] api::cl_context
  native_context() const noexcept
  {
    return __ctx;
  }

  [[nodiscard]] bool
  readable() const noexcept
  {
    return __mem && __access != buffer_access::write_only;
  }

  [[nodiscard]] bool
  writable() const noexcept
  {
    return __mem && __access != buffer_access::read_only;
  }

  void
  reset() noexcept
  {
    if ( __mem ) __api::clReleaseMemObject(__mem);
    __mem = nullptr;
    __ctx = nullptr;
    __bytes = 0;
    __access = {};
  }

  [[nodiscard]] usize
  size() const noexcept
  {
    return __bytes;
  }

  [[nodiscard]] bool
  contains(usize bytes, usize offset = 0) const noexcept
  {
    return bytes && offset <= __bytes && bytes <= __bytes - offset;
  }
};

class program
{
  friend class device;
  template<u32> friend class kernel;
  __api::context *__ctx{};
  __api::device *__dev{};
  __api::program *__code{};
  bool __built{};

public:
  program() = default;
  program(const program &) = delete;
  program &operator=(const program &) = delete;

  ~program() { reset(); }

  [[nodiscard]] api::cl_program
  native_handle() const noexcept
  {
    return __code;
  }

  void
  reset() noexcept
  {
    if ( __code ) __api::clReleaseProgram(__code);
    __ctx = nullptr;
    __dev = nullptr;
    __code = nullptr;
    __built = false;
  }

  [[nodiscard]] bool
  ready() const noexcept
  {
    return __built;
  }

  [[nodiscard]] i32
  binary(u8 *out, usize capacity, usize *required = nullptr) const noexcept
  {
    if ( !ready() ) return api::value::cl_invalid_program_executable;
    if ( !out && !required ) return invalid_value;
    usize size{};
    if ( i32 err = api::clGetProgramInfo(__code, api::value::cl_program_binary_sizes, sizeof(size), &size, nullptr) ) return err;
    if ( required ) *required = size;
    if ( !size ) return api::value::cl_invalid_binary;
    if ( !out ) return 0;
    if ( capacity < size ) return invalid_value;
    return api::clGetProgramInfo(__code, api::value::cl_program_binaries, sizeof(out), &out, nullptr);
  }

  [[nodiscard]] i32
  build_log(char *out, usize bytes, usize *required = nullptr) const noexcept
  {
    if ( !__code ) return invalid_program;
    if ( (!out && !required) || (out && !bytes) ) return invalid_value;
    return __api::clGetProgramBuildInfo(__code, __dev, __api::build_log, bytes, out, required);
  }
};

class event
{
  friend class device;
  __api::event *__handle{};

public:
  event() = default;
  event(const event &) = delete;
  event &operator=(const event &) = delete;

  ~event() { reset(); }

  [[nodiscard]] api::cl_event
  native_handle() const noexcept
  {
    return __handle;
  }

  void
  reset() noexcept
  {
    if ( __handle ) __api::clReleaseEvent(__handle);
    __handle = nullptr;
  }

  [[nodiscard]] bool
  valid() const noexcept
  {
    return __handle;
  }

  [[nodiscard]] i32
  wait() const noexcept
  {
    return __handle ? __api::clWaitForEvents(1, &__handle) : invalid_event;
  }

  [[nodiscard]] i32
  status(i32 &state) const noexcept
  {
    if ( !__handle ) return invalid_event;
    return __api::clGetEventInfo(__handle, __api::execution_status, sizeof(state), &state, nullptr);
  }

  [[nodiscard]] i32
  duration_ns(u64 &ns) const noexcept
  {
    if ( !__handle ) return invalid_event;
    u64 start{}, end{};
    i32 err{};
    if ( (err = __api::clGetEventProfilingInfo(__handle, __api::start_time, sizeof(start), &start, nullptr))
         || (err = __api::clGetEventProfilingInfo(__handle, __api::end_time, sizeof(end), &end, nullptr)) )
      return err;
    if ( end < start ) return profiling_unavailable;
    ns = end - start;
    return 0;
  }
};

template<u32 Capacity> class kernel
{
  static_assert(Capacity > 0);
  friend class device;

  enum class __kind : u8 { unknown, memory, local, value };

  struct __argument {
    __api::buffer *mem{};
    usize local{};
    u8 scalar_bytes{};
    bool bound{};
    __kind kind{};
  };

  __api::context *__ctx{};
  __api::kernel *__fn{};
  micron::aggregate_array<__argument, Capacity> __args{};
  u32 __count{}, __bound{};
  usize __group_size{};
  micron::aggregate_array<usize, 3> __required{};
  usize __multiple{};
  u64 __free_local{};

  // With -cl-kernel-arg-info, reject even the first misbinding before a
  // pointer-sized scalar can be interpreted as a driver object handle.
  [[nodiscard]] i32
  __argument_kinds() noexcept
  {
    for ( u32 j = 0; j < __count; ++j ) {
      api::cl_kernel_arg_address_qualifier address{};
      if ( i32 err = __api::argument_address(__fn, j, address) ) return err;
      if ( !address ) break;
      switch ( address ) {
      case api::value::cl_kernel_arg_address_global:
      case api::value::cl_kernel_arg_address_constant:
        __args[j].kind = __kind::memory;
        break;
      case api::value::cl_kernel_arg_address_local:
        __args[j].kind = __kind::local;
        break;
      case api::value::cl_kernel_arg_address_private:
        __args[j].kind = __kind::value;
        break;
      }
    }
    return 0;
  }

  [[nodiscard]] i32
  __set(u32 index, usize bytes, const void *value, __api::buffer *mem, usize local) noexcept
  {
    if ( !__fn ) return invalid_kernel;
    if ( index >= Capacity || index >= __count ) return invalid_arg_index;
    auto &arg = __args[index];
    if ( !bytes || local > __free_local + arg.local ) return invalid_arg_size;
    const auto kind = mem ? __kind::memory : local ? __kind::local : __kind::value;
    if ( (arg.kind != __kind::unknown && arg.kind != kind) || (arg.scalar_bytes && bytes != arg.scalar_bytes) ) return invalid_arg_size;
    // NOTE: the driver does not retain memory objects on behalf of kernel arguments
    if ( mem )
      if ( i32 err = __api::clRetainMemObject(mem) ) return err;
    if ( i32 err = __api::clSetKernelArg(__fn, index, bytes, value) ) {
      if ( mem ) __api::clReleaseMemObject(mem);
      // NOTE: an opencl resource error may unset the previous argument
      if ( arg.bound && (err == out_of_resources || err == out_of_host_memory) ) {
        arg.bound = false;
        --__bound;
      }
      return err;
    }
    if ( arg.mem ) __api::clReleaseMemObject(arg.mem);
    if ( !arg.bound ) ++__bound;
    __free_local = __free_local + arg.local - local;
    arg = { mem, local, static_cast<u8>(mem || local ? 0 : bytes), true, kind };
    return 0;
  }

public:
  kernel() = default;
  kernel(const kernel &) = delete;
  kernel &operator=(const kernel &) = delete;

  ~kernel() { reset(); }

  [[nodiscard]] api::cl_kernel
  native_handle() const noexcept
  {
    return __fn;
  }

  void
  reset() noexcept
  {
    if ( __fn ) __api::clReleaseKernel(__fn);
    for ( u32 j = 0; j < __count; ++j ) {
      if ( __args[j].mem ) __api::clReleaseMemObject(__args[j].mem);
      __args[j] = {};
    }
    __ctx = nullptr;
    __fn = nullptr;
    __count = __bound = 0;
    __required = {};
    __group_size = __multiple = __free_local = 0;
  }

  [[nodiscard]] u32
  argument_count() const noexcept
  {
    return __count;
  }

  // NOTE: enqueued commands keep their own references until completion
  void
  release_buffers() noexcept
  {
    for ( u32 j = 0; j < __count; ++j ) {
      auto &arg = __args[j];
      if ( !arg.mem ) continue;
      __api::clReleaseMemObject(arg.mem);
      arg.mem = nullptr;
      if ( arg.bound ) --__bound;
      arg.bound = false;
    }
  }

  // Cached launches rebind every slot. Do not charge a new local argument
  // for bytes reserved by later slots of the preceding launch.
  void
  release_arguments() noexcept
  {
    for ( u32 j = 0; j < __count; ++j ) {
      auto &arg = __args[j];
      if ( arg.mem ) __api::clReleaseMemObject(arg.mem);
      arg.mem = nullptr;
      __free_local += arg.local;
      arg.local = 0;
      arg.bound = false;
    }
    __bound = 0;
  }

  [[nodiscard]] usize
  group_limit() const noexcept
  {
    return __group_size;
  }

  [[nodiscard]] usize
  preferred_multiple() const noexcept
  {
    return __multiple;
  }

  [[nodiscard]] bool
  ready() const noexcept
  {
    return __fn && __bound == __count;
  }

  [[nodiscard]] i32
  set(u32 index, const buffer &b) noexcept
  {
    if ( !b.__mem ) return invalid_buffer;
    if ( b.__ctx != __ctx ) return invalid_context;
    return __set(index, sizeof(b.__mem), &b.__mem, b.__mem, 0);
  }

  [[nodiscard]] i32
  set(u32 index, local_memory scratch) noexcept
  {
    return __set(index, scratch.bytes, nullptr, nullptr, scratch.bytes);
  }

  template<class T, usize N, class Tag>
    requires(N == 2 || N == 4 || N == 8 || N == 16) && scalar<T>
  [[nodiscard]] i32
  set(u32 index, const api::__vector_type<T, N, Tag> &value) noexcept
  {
    return __set(index, sizeof(value), &value, nullptr, 0);
  }

  template<scalar T>
  [[nodiscard]] i32
  set(u32 index, T value) noexcept
  {
    return __set(index, sizeof(T), &value, nullptr, 0);
  }
};

class device
{
  __api::context *__ctx{};
  __api::device *__dev{};
  __api::queue *__queue{};
  device_info __info{};
  compute_stats __stats{};

  [[nodiscard]] i32
  __check(const buffer &b, usize bytes, usize offset) const noexcept
  {
    if ( !__queue ) return invalid_queue;
    if ( !b.__mem ) return invalid_buffer;
    if ( b.__ctx != __ctx ) return invalid_context;
    return b.contains(bytes, offset) ? 0 : invalid_value;
  }

  template<class F>
  [[nodiscard]] i32
  __submit(event *done, F issue) noexcept
  {
    if ( done && done->valid() ) return invalid_event;
    __api::event *result{};
    i32 err = issue(done ? &result : nullptr);
    if ( !err && done ) done->__handle = result;
    return err;
  }

  template<bool Host>
  [[nodiscard]] i32
  __allocate(buffer &b, usize bytes, buffer_access access) noexcept
  {
    if ( !__ctx ) return invalid_context;
    if ( b.__mem ) return invalid_operation;
    if ( !bytes || bytes > __info.limits.allocation_bytes ) return invalid_buffer_size;
    if ( access > buffer_access::write_only ) return invalid_value;
    const u64 flags = access == buffer_access::read_only    ? api::value::cl_mem_read_only
                      : access == buffer_access::write_only ? api::value::cl_mem_write_only
                                                            : api::value::cl_mem_read_write;
    i32 err{};
    auto mem = __api::clCreateBuffer(__ctx, flags | (Host ? api::value::cl_mem_alloc_host_ptr : 0), bytes, nullptr, &err);
    if ( err || !mem ) return err ? err : out_of_resources;
    b.__mem = mem;
    b.__ctx = __ctx;
    b.__bytes = bytes;
    b.__access = access;
    ++__stats.allocations;
    __stats.allocated_bytes += bytes;
    return 0;
  }

  [[nodiscard]] i32
  __build(program &p, api::cl_program code, const char *options) const noexcept
  {
    if ( !code ) return invalid_program;
    p.__code = code;
    p.__ctx = __ctx;
    p.__dev = __dev;
    i32 err = api::clBuildProgram(code, 1, &__dev, options, nullptr, nullptr);
    p.__built = !err;
    return err;
  }

public:
  static constexpr i32 invalid_argument = invalid_value, invalid_state = invalid_operation;
  using buffer_type = buffer;
  using program_type = program;
  using event_type = event;
  template<u32 Capacity> using kernel_type = kernel<Capacity>;

  device() = default;
  device(const device &) = delete;
  device &operator=(const device &) = delete;

  ~device() { reset(); }

  [[nodiscard]] api::cl_context
  native_context() const noexcept
  {
    return __ctx;
  }

  [[nodiscard]] api::cl_device_id
  native_device() const noexcept
  {
    return __dev;
  }

  [[nodiscard]] api::cl_command_queue
  native_queue() const noexcept
  {
    return __queue;
  }

  void
  reset() noexcept
  {
    if ( __queue ) {
      __api::clFinish(__queue);
      __api::clReleaseCommandQueue(__queue);
    }
    if ( __ctx ) __api::clReleaseContext(__ctx);
    __queue = nullptr;
    __ctx = nullptr;
    __dev = nullptr;
    __info = {};
    __stats = {};
  }

  [[nodiscard]] const device_info &
  info() const noexcept
  {
    return __info;
  }

  [[nodiscard]] const compute_stats &
  stats() const noexcept
  {
    return __stats;
  }

  [[nodiscard]] bool
  ready() const noexcept
  {
    return __queue;
  }

  [[nodiscard]] i32
  open(u32 index, bool profile = false) noexcept
  {
    if ( ready() ) return invalid_operation;
    __api::platform *parent{};
    __api::device *dev{};
    device_info info{};
    if ( i32 err = __api::find(index, info.adapter, parent, dev) ) return err;
    if ( i32 err = __api::limits_for(dev, info) ) return err;
    if ( !info.available ) return device_not_available;
    if ( !info.supports_1_2() ) return invalid_operation;
    if ( profile && !info.limits.profiling ) return invalid_queue_properties;
    if ( i32 err = __api::open_queue(parent, dev, profile, __ctx, __queue) ) return err;
    __info = info;
    __dev = dev;
    return 0;
  }

  [[nodiscard]] i32
  allocate(buffer &b, usize bytes, buffer_access access = buffer_access::read_write) noexcept
  {
    return __allocate<false>(b, bytes, access);
  }

  [[nodiscard]] i32
  allocate_host(buffer &b, usize bytes) noexcept
  {
    return __allocate<true>(b, bytes, buffer_access::read_write);
  }

  [[nodiscard]] i32
  build(program &p, const char *source, const char *options = nullptr) const noexcept
  {
    if ( !__ctx ) return invalid_context;
    if ( !__info.compiler ) return compiler_not_available;
    if ( p.__code ) return invalid_operation;
    if ( !source || !*source ) return invalid_value;
    i32 err{};
    auto code = __api::clCreateProgramWithSource(__ctx, 1, &source, nullptr, &err);
    if ( err ) return err;
    return __build(p, code, options);
  }

  [[nodiscard]] i32
  build_binary(program &p, const u8 *binary, usize bytes, const char *options = nullptr) const noexcept
  {
    if ( !__ctx ) return invalid_context;
    if ( p.__code ) return invalid_operation;
    if ( !binary || !bytes ) return invalid_value;
    i32 status{}, err{};
    auto code = api::clCreateProgramWithBinary(__ctx, 1, &__dev, &bytes, &binary, &status, &err);
    if ( err ) return err;
    if ( status ) {
      if ( code ) api::clReleaseProgram(code);
      return status;
    }
    return __build(p, code, options);
  }

  [[nodiscard]] i32
  build_il(program &p, const void *il, usize bytes, api::clCreateProgramWithILKHR_fn create_il,
           const char *options = nullptr) const noexcept
  {
    if ( !__ctx ) return invalid_context;
    if ( !create_il || p.__code ) return invalid_operation;
    if ( !il || !bytes ) return invalid_value;
    i32 err{};
    auto code = create_il(__ctx, il, bytes, &err);
    if ( err ) return err;
    return __build(p, code, options);
  }

  template<u32 N>
  [[nodiscard]] i32
  create(kernel<N> &k, const program &p, const char *entry) const noexcept
  {
    if ( !__ctx || __ctx != p.__ctx ) return invalid_context;
    if ( !p.ready() ) return invalid_program;
    if ( k.__fn ) return invalid_operation;
    if ( !entry || !*entry ) return invalid_value;
    i32 err{};
    auto fn = __api::clCreateKernel(p.__code, entry, &err);
    if ( err || !fn ) return err ? err : invalid_kernel;
    k.__fn = fn;
    auto query = [&](u32 key, auto &out) { return __api::clGetKernelWorkGroupInfo(fn, __dev, key, sizeof(out), &out, nullptr); };
    u32 count{};
    u64 local{};
    if ( (err = __api::kernel_shape(fn, __dev, count, k.__group_size, k.__required))
         || (err = query(__api::preferred_multiple, k.__multiple)) || (err = query(__api::kernel_local_memory, local)) || count > N
         || local > __info.limits.local_bytes ) {
      k.reset();
      if ( err ) return err;
      return count > N ? invalid_kernel_args : out_of_resources;
    }
    k.__ctx = __ctx;
    k.__count = count;
    k.__free_local = __info.limits.local_bytes - local;
    if ( (err = k.__argument_kinds()) ) {
      k.reset();
      return err;
    }
    return 0;
  }

  [[nodiscard]] i32
  flush() noexcept
  {
    return __queue ? __api::clFlush(__queue) : invalid_queue;
  }

  [[nodiscard]] i32
  finish() noexcept
  {
    if ( !__queue ) return invalid_queue;
    ++__stats.blocking_calls;
    return __api::clFinish(__queue);
  }

private:
  template<bool Write, class Pointer>
  [[nodiscard]] i32
  __transfer(const buffer &b, Pointer data, usize bytes, usize offset, event *done) noexcept
  {
    if ( !data ) return invalid_value;
    if ( i32 err = __check(b, bytes, offset) ) return err;
    i32 err = __submit(done, [&](__api::event **out) {
      if constexpr ( Write )
        return __api::clEnqueueWriteBuffer(__queue, b.__mem, !done, offset, bytes, data, 0, nullptr, out);
      else
        return __api::clEnqueueReadBuffer(__queue, b.__mem, !done, offset, bytes, data, 0, nullptr, out);
    });
    if ( !err ) {
      if ( !done ) ++__stats.blocking_calls;
      (Write ? __stats.uploaded_bytes : __stats.downloaded_bytes) += bytes;
    }
    return err;
  }

public:
  [[nodiscard]] i32
  write(const buffer &b, const void *src, usize bytes, usize offset = 0) noexcept
  {
    return __transfer<true>(b, src, bytes, offset, nullptr);
  }

  [[nodiscard]] i32
  read(const buffer &b, void *dst, usize bytes, usize offset = 0) noexcept
  {
    return __transfer<false>(b, dst, bytes, offset, nullptr);
  }

  // NOTE: keep host storage alive and untouched until the transfer completes
  [[nodiscard]] i32
  write_async(event &done, const buffer &b, const void *src, usize bytes, usize offset = 0) noexcept
  {
    return __transfer<true>(b, src, bytes, offset, &done);
  }

  [[nodiscard]] i32
  read_async(event &done, const buffer &b, void *dst, usize bytes, usize offset = 0) noexcept
  {
    return __transfer<false>(b, dst, bytes, offset, &done);
  }

  [[nodiscard]] i32
  copy(const buffer &src, const buffer &dst, usize bytes, usize src_offset = 0, usize dst_offset = 0, event *done = nullptr) noexcept
  {
    if ( i32 err = __check(src, bytes, src_offset) ) return err;
    if ( i32 err = __check(dst, bytes, dst_offset) ) return err;
    if ( src.__mem == dst.__mem && (src_offset > dst_offset ? src_offset - dst_offset : dst_offset - src_offset) < bytes )
      return copy_overlap;
    i32 err = __submit(done, [&](__api::event **out) {
      return __api::clEnqueueCopyBuffer(__queue, src.__mem, dst.__mem, src_offset, dst_offset, bytes, 0, nullptr, out);
    });
    if ( !err ) __stats.copied_bytes += bytes;
    return err;
  }

  template<scalar T>
  [[nodiscard]] i32
  fill(const buffer &b, T pattern, usize bytes, usize offset = 0, event *done = nullptr) noexcept
  {
    if ( i32 err = __check(b, bytes, offset) ) return err;
    if ( offset % sizeof(T) || bytes % sizeof(T) ) return invalid_value;
    i32 err = __submit(done, [&](__api::event **out) {
      return __api::clEnqueueFillBuffer(__queue, b.__mem, &pattern, sizeof(T), offset, bytes, 0, nullptr, out);
    });
    if ( !err ) __stats.filled_bytes += bytes;
    return err;
  }

  template<u32 N>
  [[nodiscard]] i32
  validate(const kernel<N> &k, const compute_range &range) const noexcept
  {
    if ( !__queue ) return invalid_queue;
    if ( !k.__fn ) return invalid_kernel;
    if ( k.__ctx != __ctx ) return invalid_context;
    if ( !k.ready() ) return invalid_kernel_args;
    if ( !range.valid(__info.limits) ) return invalid_group_size;
    usize remaining = k.__group_size;
    for ( u32 j = 0; j < 3; ++j ) {
      const usize local = j < range.dimensions ? range.local[j] : 1;
      if ( local > remaining || (k.__required[j] && k.__required[j] != local) ) return invalid_group_size;
      remaining /= local;
    }
    return 0;
  }

  template<u32 N>
  [[nodiscard]] i32
  enqueue(const kernel<N> &k, const compute_range &range, event *done = nullptr) noexcept
  {
    if ( i32 err = validate(k, range) ) return err;
    i32 err = __submit(done, [&](__api::event **out) {
      return __api::clEnqueueNDRangeKernel(__queue, k.__fn, range.dimensions, nullptr, range.global.data(), range.local.data(), 0, nullptr,
                                           out);
    });
    if ( !err ) ++__stats.dispatches;
    return err;
  }
};
}      // namespace micron::cl
