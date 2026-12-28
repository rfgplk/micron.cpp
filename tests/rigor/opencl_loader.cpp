//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include <micron/gfx/opencl.hpp>
#include <micron/opencl.hpp>
#include <micron/parallel/device.hpp>

#include "../snowball/snowball.hpp"

struct _cl_platform_id { };

struct _cl_device_id { };

struct _cl_context { };

struct _cl_command_queue { };

struct _cl_program { };

struct _cl_kernel { };

struct _cl_mem { };

namespace cl = micron::cl;
namespace api = cl::__api;
using namespace micron::parallel;
using sb::require_true;
static_assert(!device_element<volatile u32> && !device_element<const u32> && !device_element<void *> && device_element<f32>);
static_assert(cl::scalar<f32> && cl::scalar<u64> && !cl::scalar<bool> && !cl::scalar<u32 *>);
static_assert(!kernel_argument<cl::kernel<>, u32 *> && kernel_argument<cl::kernel<>, cl::buffer>);
static_assert(cl::compute_adapter{}.name.size() == 256);
static_assert(sizeof(cl::compute_adapter) == 257 && alignof(cl::compute_adapter) == alignof(char));
static_assert(micron::is_trivially_copyable_v<cl::compute_adapter>);
static_assert(sizeof(cl::compute_grid) == 2 * sizeof(u32) + 4 * sizeof(usize));
static_assert(cl::compute_grid{ 1, 4, 16 }.count() == 1);
static_assert(cl::compute_grid{ 1, 4, 16, 24 }.count() == 2);
static_assert(cl::compute_range{ 1, 16, 0, 0, 4 }.local[0] == 4);
static_assert(cl::compute_grid{ 1, 4, { 16 } }.count() == 1);
static_assert(cl::compute_range{ 1, { 16 }, { 4 } }.local[1] == 0);
static_assert(!cl::device_info{ .version = "OpenCL 1.1 example" }.supports_1_2());
static_assert(cl::device_info{ .version = "OpenCL 1.2 example" }.supports_1_2());
static_assert(cl::device_info{ .version = "OpenCL 3.0" }.supports_1_2());
static_assert(cl::device_info{ .version = "OpenCL 10.1 vendor" }.supports_1_2());
static_assert(!cl::device_info{ .version = "OpenCL 2.0bad" }.supports_1_2());
static_assert(!cl::device_info{ .version = "OpenCL 3." }.supports_1_2());
static_assert(!cl::device_info{ .version = "OpenCL 0.9" }.supports_1_2());
static_assert(!cl::device_info{ .version = "OpenCL C 3.0" }.supports_1_2());
static_assert(micron::is_same_v<micron::gfx::opencl::compute_plan, cl::compute_plan>);

static_assert(cl::api::extension_function<cl::api::clCreateProgramWithILKHR_fn> && !cl::api::extension_function<void *>);
static_assert(kernel_argument<cl::kernel<>, cl::api::cl_uint3> && kernel_argument<cl::kernel<>, cl::api::cl_double16>);
static_assert(sizeof(cl::api::cl_uint3) == 16 && alignof(cl::api::cl_double16) == 128);
static_assert(!micron::is_same_v<cl::api::cl_half4, cl::api::cl_ushort4>);

namespace micron::cl::__api
{
static platform platforms[2];
static device adapter;
static context ctx;
static queue commands;
static program code;
static kernel fn;
static buffer memory;
static i32 set_error{}, queue_error{};
static i32 argument_error{};
static u32 qualifier{}, sets{}, rejected_options{};
static bool null_program{}, null_kernel{}, null_memory{}, reject_options{};
static bool all_failed{}, null_context{}, null_queue{}, large_strings{}, bad_name{}, short_type{}, many_axes{}, short_axes{};
static u32 bits = 32;
static u64 half_config{}, double_config{}, dot_config{};
static u32 contexts{}, queues{}, programs{}, kernels{}, references{}, enqueues{}, waits{};

static bool versioned{}, missing{}, malformed{}, empty{}, missing_base{}, invalid_versions{};
static u32 lookups{};
static cl_name_version versions[]{ { value::cl_make_version(0, 9, 4), "cl_khr_command_buffer" },
                                   { value::cl_make_version(0, 9, 1), "cl_khr_command_buffer_mutable_dispatch" },
                                   { value::cl_make_version(1, 0, 1), "cl_ext_buffer_device_address" },
                                   { value::cl_make_version(0, 9, 2), "cl_khr_command_buffer_multi_device" } };
static cl_name_version icd{ value::cl_make_version(1, 0, 0), "cl_khr_icd" };

template<class T>
i32
reply(const T &data, usize capacity, void *out, usize *written)
{
  if ( written ) *written = sizeof(data);
  if ( !out ) return 0;
  if ( capacity < sizeof(data) ) return invalid_value;
  micron::memcpy(static_cast<char *>(out), reinterpret_cast<const char *>(&data), sizeof(data));
  return 0;
}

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
clGetPlatformInfo(platform *p, u32 key, usize capacity, void *out, usize *written)
{
  if ( p != &platforms[1] ) return value::cl_invalid_platform;
  if ( key == value::cl_platform_extensions_with_version ) return versioned ? reply(icd, capacity, out, written) : invalid_value;
  if ( key != value::cl_platform_extensions ) return invalid_value;
  if ( malformed ) {
    constexpr char bad[]{ 'x' };
    return reply(bad, capacity, out, written);
  }
  return reply("cl_khr_icd", capacity, out, written);
}

void *
clGetExtensionFunctionAddressForPlatform(platform *p, const char *name)
{
  ++lookups;
  if ( p != &platforms[1] || !name || !*name || missing ) return nullptr;
  return reinterpret_cast<void *>(&clGetPlatformIDs);
}

i32
clGetDeviceInfo(device *, u32 key, usize capacity, void *out, usize *written)
{
  switch ( key ) {
  case value::cl_device_platform:
    return reply(&platforms[1], capacity, out, written);
  case value::cl_device_extensions:
    if ( empty ) return reply("", capacity, out, written);
    if ( missing_base ) return reply("cl_khr_command_buffer_mutable_dispatch cl_khr_command_buffer_multi_device", capacity, out, written);
    return reply(
        " cl_khr_fp16_extra  cl_khr_il_program cl_intel_sharing_format_query cl_khr_gl_sharing "
        "cl_khr_command_buffer_mutable_dispatch cl_khr_command_buffer cl_ext_buffer_device_address cl_khr_command_buffer_multi_device ",
        capacity, out, written);
  case value::cl_device_extensions_with_version:
    if ( invalid_versions ) return reply(u32{ 1 }, capacity, out, written);
    return versioned ? reply(versions, capacity, out, written) : invalid_value;
  case device_type:
    if ( short_type ) return reply(u32{ value::cl_device_type_gpu }, capacity, out, written);
    return reply(u64{ value::cl_device_type_gpu }, capacity, out, written);
  case device_name: {
    if ( large_strings ) {
      char name[1025]{};
      for ( usize i = 0; i + 1 < sizeof(name); ++i ) name[i] = 'n';
      if ( bad_name ) name[sizeof(name) - 1] = '!';
      return reply(name, capacity, out, written);
    }
    if ( capacity != 256 ) return invalid_value;
    cl::compute_name name{};
    name[0] = 'a';
    name[254] = 'z';
    if ( bad_name ) name[255] = '!';
    return reply(name, capacity, out, written);
  }
  case vendor:
    return reply("vendor", capacity, out, written);
  case driver_version:
    if ( large_strings ) {
      char driver[257]{};
      for ( usize i = 0; i + 1 < sizeof(driver); ++i ) driver[i] = 'd';
      return reply(driver, capacity, out, written);
    }
    return reply("driver", capacity, out, written);
  case device_version:
    return reply("OpenCL 1.2", capacity, out, written);
  case available:
  case compiler:
  case compute_units:
    return reply(u32{ 1 }, capacity, out, written);
  case address_bits:
    return reply(bits, capacity, out, written);
  case dimensions:
    return reply(many_axes ? 24u : 3u, capacity, out, written);
  case group_size:
    return reply(usize{ 64 }, capacity, out, written);
  case item_sizes:
    if ( short_axes ) return reply(usize{ 64 }, capacity, out, written);
    if ( many_axes ) return reply(micron::aggregate_array<usize, 24>{ 64, 32, 8 }, capacity, out, written);
    return reply(micron::aggregate_array<usize, 3>{ 64, 32, 8 }, capacity, out, written);
  case allocation_size:
    return reply(u64{ 256 }, capacity, out, written);
  case global_memory:
  case local_memory_size:
    return reply(u64{ 8192 }, capacity, out, written);
  case queue_properties:
    return reply(u64{}, capacity, out, written);
  case double_fp:
    return double_config ? reply(double_config, capacity, out, written) : invalid_value;
  case half_fp:
    return half_config ? reply(half_config, capacity, out, written) : invalid_value;
  case integer_dot:
    return dot_config ? reply(dot_config, capacity, out, written) : invalid_value;
  }
  return invalid_value;
}

context *
clCreateContext(const intptr_t *properties, u32 count, device *const *devices, void (*)(const char *, const void *, usize, void *), void *,
                i32 *error)
{
  if ( !properties || properties[0] != context_platform || properties[1] != reinterpret_cast<intptr_t>(&platforms[1]) || properties[2]
       || count != 1 || !devices || *devices != &adapter ) {
    *error = invalid_value;
    return nullptr;
  }
  *error = 0;
  if ( null_context ) return nullptr;
  ++contexts;
  return &ctx;
}

queue *
clCreateCommandQueue(context *, device *, u64, i32 *error)
{
  *error = queue_error;
  if ( *error || null_queue ) return nullptr;
  ++queues;
  return &commands;
}

program *
clCreateProgramWithSource(context *, u32, const char **, const usize *, i32 *error)
{
  *error = 0;
  if ( null_program ) return nullptr;
  ++programs;
  return &code;
}

i32
clBuildProgram(program *, u32, device *const *, const char *options, void (*)(program *, void *), void *)
{
  if ( reject_options && options ) {
    ++rejected_options;
    return value::cl_invalid_build_options;
  }
  return 0;
}

buffer *
clCreateBuffer(context *, u64, usize, void *, i32 *error)
{
  *error = 0;
  if ( null_memory ) return nullptr;
  ++references;
  return &memory;
}

kernel *
clCreateKernel(program *, const char *, i32 *error)
{
  *error = 0;
  if ( null_kernel ) return nullptr;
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
clGetKernelArgInfo(kernel *, u32 index, u32 key, usize capacity, void *out, usize *written)
{
  if ( argument_error ) return argument_error;
  if ( !qualifier ) return value::cl_kernel_arg_info_not_available;
  if ( index || key != value::cl_kernel_arg_address_qualifier ) return invalid_value;
  return reply(qualifier, capacity, out, written);
}

i32
clGetKernelWorkGroupInfo(kernel *, device *, u32 key, usize bytes, void *out, usize *)
{
  if ( key == required_group && bytes != 3 * sizeof(usize) ) return invalid_value;
  if ( key == kernel_group_size ) *static_cast<usize *>(out) = 8;
  return 0;
}

i32
clSetKernelArg(kernel *, u32, usize, const void *)
{
  ++sets;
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
}      // namespace micron::cl::__api

void
extension_checks()
{
  sb::test_case("extension scope and command revisions");
  namespace reg = cl::api;
  cl::extensions names;
  usize needed{};
  alignas(8) char raw[768]{};
  char *storage = raw + 1;
  constexpr usize capacity = sizeof(raw) - 1;
  require_true(names.load(nullptr, nullptr, 0, &needed) == reg::value::cl_invalid_device);
  require_true(!names.load(&api::adapter, nullptr, 0, &needed) && needed < capacity);
  require_true(names.load(&api::adapter, storage, needed - 1) == cl::invalid_value);
  require_true(!names.load(&api::adapter, storage, needed));
  require_true(!names.device_supports("cl_khr_fp16") && names.device_supports("cl_khr_fp16_extra"));
  require_true(!names.device_supports("cl_khr_il_program ") && !names.device_supports("cl_khr_icd"));
  require_true(names.platform_supports("cl_khr_icd") && !names.platform_supports("cl_khr_il_program"));
  require_true(!names.resolve(reg::clIcdGetPlatformIDsKHR) && !names.resolve_platform(reg::clCreateProgramWithILKHR));
  require_true(!names.resolve_platform(reg::clIcdGetFunctionAddressForPlatformKHR)
               && !names.resolve_platform(reg::clIcdSetPlatformDispatchDataKHR));
  require_true(!names.resolve(reg::clCreateCommandBufferKHR) && !names.resolve(reg::clUpdateMutableCommandsKHR));
  require_true(!names.resolve(reg::clGetSupportedD3D10TextureFormatsINTEL) && !api::lookups);
  require_true(names.resolve(reg::clGetSupportedGLTextureFormatsINTEL) && names.resolve_platform(reg::clIcdGetPlatformIDsKHR));
  api::missing = true;
  require_true(!names.resolve(reg::clCreateProgramWithILKHR) && api::lookups == 3);
  api::missing = false;
  require_true(names.resolve(reg::clCreateProgramWithILKHR) && api::lookups == 4);
  api::versioned = true;
  require_true(!names.load(&api::adapter, storage, capacity, &needed) && needed < capacity);
  require_true(names.device_revision("cl_khr_command_buffer") == reg::value::cl_make_version(0, 9, 4));
  require_true(!names.device_revision("cl_khr_command") && names.platform_revision("cl_khr_icd") == api::icd.version);
  require_true(!names.resolve_platform(reg::clIcdGetFunctionAddressForPlatformKHR)
               && !names.resolve_platform(reg::clIcdSetPlatformDispatchDataKHR));
  require_true(!names.resolve(reg::clCreateCommandBufferKHR) && !names.resolve(reg::clUpdateMutableCommandsKHR) && api::lookups == 4);
  require_true(!names.resolve(reg::clSetKernelArgDevicePointerEXT) && api::lookups == 4);
  api::versions[2].version = reg::value::cl_make_version(1, 0, 2);
  api::versions[1].version = reg::value::cl_make_version(0, 9, 5);
  require_true(!names.load(&api::adapter, storage, needed));
  require_true(!names.resolve(reg::clUpdateMutableCommandsKHR) && !names.resolve(reg::clRemapCommandBufferKHR) && api::lookups == 4);
  api::versions[0].version = reg::value::cl_make_version(0, 9, 7);
  require_true(!names.load(&api::adapter, storage, needed));
  require_true(!names.resolve(reg::clGetMutableCommandInfoKHR) && names.resolve(reg::clRemapCommandBufferKHR));
  api::versions[0].version = reg::value::cl_make_version(0, 9, 8);
  require_true(!names.load(&api::adapter, storage, needed));
  require_true(!names.resolve(reg::clCreateCommandBufferKHR) && names.resolve(reg::clUpdateMutableCommandsKHR));
  api::versions[0].version = reg::value::cl_make_version(1, 0, 1);
  api::icd.version = reg::value::cl_make_version(2, 0, 0);
  require_true(!names.load(&api::adapter, storage, needed));
  require_true(names.resolve(reg::clCreateCommandBufferKHR) && names.resolve(reg::clUpdateMutableCommandsKHR));
  require_true(names.resolve(reg::clSetKernelArgDevicePointerEXT));
  require_true(names.resolve_platform(reg::clIcdGetFunctionAddressForPlatformKHR)
               && names.resolve_platform(reg::clIcdSetPlatformDispatchDataKHR));
  api::missing_base = true;
  require_true(!names.load(&api::adapter, storage, needed));
  require_true(!names.resolve(reg::clUpdateMutableCommandsKHR) && !names.resolve(reg::clRemapCommandBufferKHR));
  api::missing_base = false;
  api::versions[0].version = reg::value::cl_make_version(2, 0, 0);
  api::versions[2].version = reg::value::cl_make_version(2, 0, 0);
  require_true(!names.load(&api::adapter, storage, needed));
  require_true(!names.resolve(reg::clCreateCommandBufferKHR) && !names.resolve(reg::clUpdateMutableCommandsKHR));
  require_true(!names.resolve(reg::clSetKernelArgDevicePointerEXT));
  api::invalid_versions = true;
  require_true(names.load(&api::adapter, storage, capacity) == cl::invalid_value && !names.platform_supports("cl_khr_icd"));
  api::invalid_versions = false;
  api::malformed = true;
  require_true(names.load(&api::adapter, storage, capacity) == cl::invalid_value && !names.device_supports("cl_khr_il_program"));
  api::malformed = false;
  api::versioned = false;
  api::empty = true;
  require_true(!names.load(&api::adapter, storage, capacity) && !names.device_supports("cl_khr_il_program"));
  sb::end_test_case();
}

void
metadata_checks()
{
  sb::test_case("device property widths and variable length results");
  cl::device_info info{};
  api::large_strings = api::many_axes = true;
  api::half_config = 1;
  api::dot_config = cl::api::value::cl_device_integer_dot_product_input_4x8bit_packed;
  require_true(!cl::query_device(0, info));
  require_true(info.adapter.gpu && info.adapter.name[254] == 'n' && !info.adapter.name[255] && info.driver[254] == 'd'
               && !info.driver[255]);
  require_true(info.limits.item_sizes[0] == 64 && info.limits.item_sizes[1] == 32 && info.limits.item_sizes[2] == 8);
  require_true(info.limits.fp16 && !info.limits.fp64 && info.limits.dot_i8x4_packed && !info.limits.dot_i8x4);
  api::half_config = 0;
  api::double_config = 1;
  api::dot_config = cl::api::value::cl_device_integer_dot_product_input_4x8bit;
  require_true(!cl::query_device(0, info));
  require_true(!info.limits.fp16 && info.limits.fp64 && !info.limits.dot_i8x4_packed && info.limits.dot_i8x4);
  api::double_config = api::dot_config = 0;
  api::bad_name = true;
  require_true(cl::query_device(0, info) == cl::invalid_value && !info.adapter.name[0]);
  api::large_strings = false;
  require_true(!cl::compute_device(0, info.adapter) && !info.adapter.name[0]);
  api::bad_name = false;
  api::short_axes = true;
  require_true(cl::query_device(0, info) == cl::invalid_value && !info.adapter.name[0]);
  api::many_axes = false;
  require_true(cl::query_device(0, info) == cl::invalid_value);
  api::short_axes = false;
  api::short_type = true;
  require_true(cl::query_device(0, info) == cl::invalid_value);
  api::short_type = false;
  api::bits = 16;
  require_true(cl::query_device(0, info) == cl::invalid_value && !info.adapter.name[0]);
  api::bits = 32;
  sb::end_test_case();
}

void
argument_checks()
{
  sb::test_case("null handles and argument address spaces on the first binding");
  namespace value = cl::api::value;
  cl::device dev;
  cl::program p;
  cl::kernel<1> k;
  cl::buffer data;
  require_true(!dev.open(0));
  api::null_program = api::null_memory = api::null_kernel = true;
  require_true(dev.build(p, "test") == cl::invalid_program && !p.ready());
  require_true(dev.allocate(data, 4) == cl::out_of_resources && !data.size() && !dev.stats().allocations);
  api::null_program = api::null_memory = false;
  require_true(!dev.build(p, "test") && !dev.allocate(data, 4));
  require_true(dev.create(k, p, "f") == cl::invalid_kernel && !k.ready());
  api::null_kernel = false;
  api::argument_error = cl::out_of_resources;
  require_true(dev.create(k, p, "f") == cl::out_of_resources && !k.ready() && !api::kernels);
  api::argument_error = 0;
  for ( u32 address : { value::cl_kernel_arg_address_global, value::cl_kernel_arg_address_constant, value::cl_kernel_arg_address_local,
                        value::cl_kernel_arg_address_private } ) {
    api::qualifier = address;
    require_true(!dev.create(k, p, "f"));
    const u32 before = api::sets;
    if ( address != value::cl_kernel_arg_address_private ) require_true(k.set(0, usize(1)) == cl::invalid_arg_size);
    if ( address != value::cl_kernel_arg_address_local ) require_true(k.set(0, cl::local_memory{ 8 }) == cl::invalid_arg_size);
    if ( address == value::cl_kernel_arg_address_local || address == value::cl_kernel_arg_address_private )
      require_true(k.set(0, data) == cl::invalid_arg_size);
    require_true(api::sets == before && !k.ready() && api::references == 1);
    if ( address == value::cl_kernel_arg_address_local )
      require_true(!k.set(0, cl::local_memory{ 8 }));
    else if ( address == value::cl_kernel_arg_address_private )
      require_true(!k.set(0, usize(1)));
    else
      require_true(!k.set(0, data));
    require_true(k.ready() && api::sets == before + 1);
    k.reset();
  }
  api::qualifier = 0;
  sb::end_test_case();
}

void
plan_checks()
{
  sb::test_case("legacy plan device limits and failed preparation cleanup");
  micron::gfx::opencl::compute_plan plan{};
  constexpr cl::compute_grid valid{ 4, 8, { 128 } };
  require_true(!plan.prepare(0, "", "f", valid) && !plan.prepare(0, "test", "", valid));
  require_true(!plan.prepare(0, "test", "f", { 1, 8, { 257 } }));
  require_true(!plan.prepare(0, "test", "f", { 0x20000000, 8, { 16 } }));
  require_true(!api::contexts && !api::queues && !api::references);
  api::qualifier = cl::api::value::cl_kernel_arg_address_private;
  require_true(!plan.prepare(0, "test", "f", valid) && !api::references);
  api::qualifier = 0;
  api::set_error = cl::invalid_arg_size;
  require_true(!plan.prepare(0, "test", "f", valid) && !plan.run());
  require_true(!api::contexts && !api::queues && !api::programs && !api::kernels && !api::references);
  api::set_error = 0;
  api::reject_options = true;
  require_true(plan.prepare(0, "test", "f", valid));
  require_true(api::rejected_options == 1);
  api::reject_options = false;
  require_true(!plan.prepare(0, "test", "f", valid) && plan.run());
  plan.reset();
  require_true(!plan.run() && !api::contexts && !api::queues && !api::programs && !api::kernels && !api::references);
  sb::end_test_case();
}

int
main()
{
  extension_checks();
  metadata_checks();
  sb::test_case("queue rollback and retained arguments");
  cl::device_info info{};
  api::all_failed = true;
  require_true(cl::query_device(0, info) == cl::out_of_resources);
  api::all_failed = false;
  require_true(!cl::query_device(0, info));
  require_true(info.adapter.name[0] == 'a' && info.adapter.name[254] == 'z' && !info.adapter.name[255]);
  require_true(info.vendor[0] == 'v' && info.driver[0] == 'd' && info.supports_1_2());
  require_true(cl::query_device(1, info) == cl::device_not_found && !info.adapter.name[0] && !info.vendor[0]);
  cl::device dev;
  api::null_context = true;
  require_true(dev.open(0) == cl::out_of_resources && !api::contexts && !dev.ready());
  api::null_context = false;
  api::null_queue = true;
  require_true(dev.open(0) == cl::out_of_resources && !api::contexts && !dev.ready());
  api::null_queue = false;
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
  constexpr cl::compute_range range{ 1, { 64 }, { 8 } };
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
  argument_checks();
  plan_checks();
  return 1;
}
