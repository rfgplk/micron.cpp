//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../snowball/snowball.hpp"
#include <micron/opencl.hpp>
#include <micron/parallel/device.hpp>
#include <micron/parallel/gpu/engine.hpp>
#include <micron/vector/vector.hpp>

using namespace micron::gfx;
namespace cl = micron::cl;
using micron::parallel::device_buffer;
using micron::parallel::device_sequence;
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

#if defined(MICRON_USE_LOADER_TLS)
thread_local volatile u32 stamp = 0xc13;
thread_local volatile u32 scratch{};

struct startup_probe {
  startup_probe()
  {
    if ( stamp != 0xc13 || scratch ) micron::sys_group_exit(6);
    scratch = 7;
  }

  ~startup_probe()
  {
    if ( stamp != 0xc14 || scratch != 8 ) micron::sys_group_exit(6);
    sb::print("opencl main thread tls survived program teardown");
  }
} probe;
#endif

constexpr compute_limits limits{ .group_size = 64, .item_sizes = { 64, 32, 4 }, .address_bits = 32 };
static_assert(compute_range{ 3, { 8, 8, 8 }, { 4, 4, 4 } }.valid(limits));
static_assert(!compute_range{ 4 }.valid(limits));
static_assert(!compute_range{ 2, { 16, 8 }, { 16, 8 } }.valid(limits));
static_assert(!compute_range{ 1, { 8 }, { 0 } }.valid(limits));
static_assert(!compute_range{ 1, { 7 }, { 4 } }.valid(limits));
static_assert(!compute_range{ 3, { 8, 8, 8 }, { 1, 1, 8 } }.valid(limits));
static_assert(!compute_range{ 1, { 0 }, { 1 } }.valid(limits));
static_assert(!micron::is_copy_constructible_v<cl::buffer> && !micron::is_copy_constructible_v<cl::kernel<>>);

constexpr char source[] = R"(
kernel void mc_transform(global const float *x, global const float *w, global float *y, uint rows, uint cols, uint inner) {
  uint c = get_global_id(0), r = get_global_id(1);
  if (r >= rows || c >= cols) return;
  float sum = w[inner * cols + c];
  for (uint j = 0; j < inner; ++j) sum += x[r * inner + j] * w[c * inner + j];
  y[r * cols + c] = sum;
}

kernel void mc_vector(global uint *x, uint3 v) {
  x[0] = v.x + 2 * v.y + 3 * v.z;
}

kernel void mc_clamp_zero(global float *x, uint n) {
  uint i = get_global_id(0);
  if (i < n) x[i] = max(x[i], 0.0f);
}

__attribute__((reqd_work_group_size(4, 1, 1)))
kernel void mc_rotate(global uint *x, local uint *tile, uint shift) {
  uint i = get_global_id(0) + get_global_size(0) * (get_global_id(1) + get_global_size(1) * get_global_id(2));
  uint j = get_local_id(0);
  tile[j] = x[i];
  barrier(CLK_LOCAL_MEM_FENCE);
  x[i] = tile[(j + shift) % 4];
}
)";

constexpr char binding_source[] = R"(
kernel void mc_bind(global uint *out, constant uint *in, local uint *a, local uint *b, uint2 ends) {
  uint i = get_local_id(0);
  a[ends.x - i] = in[i];
  b[ends.y - i] = 2 * in[i] + 10;
  barrier(CLK_LOCAL_MEM_FENCE);
  out[i] = a[ends.x - (1 - i)] + b[ends.y - i];
}
)";

void
check(i32 status)
{
  if ( status ) sb::print("opencl error ", status);
  require_true(!status);
}

void
memory(cl::device &dev)
{
  sb::test_case("buffer ranges and asynchronous transfers");
  device_buffer<cl::device, u32> a, b;
  u32 data[64]{}, result[64]{};
  require_true(a.allocate(dev, micron::numeric_limits<usize>::max()) == cl::invalid_value);
  require_true(a.allocate(dev, 0) == cl::invalid_buffer_size);
  check(a.allocate(dev, 64));
  require_true(a.allocate(dev, 1) == cl::invalid_operation && a.size() == 64);
  check(b.allocate(dev, 64));
  require_true(a.write(dev, nullptr, 1) && a.write(dev, data, 2, 63) && b.read(dev, result, 0));
  require_true(dev.read(a.storage(), result, 1, micron::numeric_limits<usize>::max())
               && b.read(dev, result, micron::numeric_limits<usize>::max(), 2));
  require_true(a.copy_to(dev, a, 3, 5, 6) == cl::copy_overlap && a.copy_to(dev, b, 2, 0, 63));
  require_true(dev.fill(b.storage(), 42u, 13) && dev.fill(b.storage(), 42u, 4, 1));
  for ( u32 j = 0; j < 64; ++j ) data[j] = 17 + 3 * j;
  cl::event upload, download;
  require_true(upload.wait() == cl::invalid_event);
  check(dev.write_async(upload, a.storage(), data, sizeof(data)));
  require_true(dev.write_async(upload, b.storage(), data, sizeof(data)) == cl::invalid_event);
  check(dev.fill(b.storage(), 42u, sizeof(data)));
  check(a.copy_to(dev, a, 4, 1, 16));
  check(a.copy_to(dev, b, 4, 16, 60));
  check(dev.read_async(download, b.storage(), result, sizeof(result)));
  check(dev.flush());
  check(download.wait());
  i32 state{};
  check(upload.status(state));
  require_true(!state);
  upload.reset();
  check(dev.write_async(upload, a.storage(), data, 4));
  check(upload.wait());
  for ( u32 j = 0; j < 64; ++j ) require_true(result[j] == (j < 60 ? 42u : data[j - 59]));
  check(a.write(dev, data, 1, 63));
  check(a.read(dev, result, 1, 63));
  require_true(result[0] == data[0]);
  require_true(dev.stats().copied_bytes == 32 && dev.stats().filled_bytes == sizeof(data));
  sb::end_test_case();
}

void
arguments(cl::device &dev, const cl::program &program, u32 index)
{
  sb::test_case("local memory and context ownership");
  cl::device other;
  check(other.open(index));
  cl::buffer a, b;
  u32 data[64]{};
  for ( u32 i = 0; i < 64; ++i ) data[i] = i;
  check(dev.allocate(a, sizeof(data)));
  check(other.allocate(b, sizeof(data)));
  require_true(dev.write(b, data, sizeof(data)) == cl::invalid_context);
  require_true(dev.copy(a, b, 4) == cl::invalid_context);
  cl::kernel<2> small;
  require_true(dev.create(small, program, "mc_rotate") == cl::invalid_kernel_args && !small.group_limit());
  cl::kernel<3> k;
  require_true(other.create(k, program, "mc_rotate") == cl::invalid_context);
  require_true(dev.create(k, program, "missing") != 0 && !k.ready());
  check(dev.create(k, program, "mc_rotate"));
  require_true(k.argument_count() == 3 && k.group_limit() >= 4 && k.preferred_multiple());
  constexpr compute_range range{ 3, { 8, 2, 4 }, { 4, 1, 1 } };
  require_true(dev.enqueue(k, range) == cl::invalid_kernel_args);
  require_true(k.set(0, b) == cl::invalid_context && k.set(3, 2u) == cl::invalid_arg_index);
  require_true(k.set(1, local_memory{ 0 }) == cl::invalid_arg_size);
  require_true(k.set(1, local_memory{ micron::numeric_limits<usize>::max() }) == cl::invalid_arg_size);
  check(k.set(0, a));
  check(k.set(1, local_memory{ 4 * sizeof(u32) }));
  check(k.set(2, 1u));
  require_true(k.set(0, static_cast<usize>(1)) == cl::invalid_arg_size && k.set(1, 1u) == cl::invalid_arg_size);
  require_true(k.set(2, a) == cl::invalid_arg_size && k.set(2, static_cast<u64>(1)) == cl::invalid_arg_size && k.ready());
  require_true(other.enqueue(k, range) == cl::invalid_context);
  require_true(dev.enqueue(k, { 1, { 64 }, { 2 } }) == cl::invalid_group_size);
  require_true(dev.enqueue(k, { 1, { 63 }, { 4 } }) == cl::invalid_group_size);
  check(dev.write(a, data, sizeof(data)));
  check(dev.enqueue(k, range));
  check(k.set(2, 2u));
  check(dev.enqueue(k, range));
  k.reset();
  check(dev.read(a, data, sizeof(data)));
  for ( u32 i = 0; i < 64; ++i ) require_true(data[i] == (i / 4) * 4 + (i + 3) % 4);
  other.reset();
  check(other.open(index));
  require_true(other.read(b, data, sizeof(data)) == cl::invalid_context);
  sb::end_test_case();
}

void
rebind(cl::device &dev)
{
  sb::test_case("argument metadata and cached dynamic local storage");
  namespace api = cl::api;
  cl::buffer a, b;
  u32 input[]{ 3, 5 }, result[2]{};
  check(dev.allocate(a, sizeof(input), buffer_access::read_only));
  check(dev.allocate(b, sizeof(result), buffer_access::write_only));
  check(dev.write(a, input, sizeof(input)));
  cl::program code;
  cl::kernel<5> k;
  auto err = dev.build(code, binding_source, "-cl-std=CL1.2 -cl-kernel-arg-info");
  if ( err == api::value::cl_invalid_build_options ) {
    code.reset();
    err = dev.build(code, binding_source, "-cl-std=CL1.2");
  }
  check(err);
  check(dev.create(k, code, "mc_bind"));
  api::cl_kernel_arg_address_qualifier address{};
  if ( !api::clGetKernelArgInfo(k.native_handle(), 0, api::value::cl_kernel_arg_address_qualifier, sizeof(address), &address, nullptr) ) {
    require_true(address == api::value::cl_kernel_arg_address_global);
    require_true(k.set(0, usize{}) == cl::invalid_arg_size);
    require_true(k.set(1, usize{}) == cl::invalid_arg_size);
    require_true(k.set(2, a) == cl::invalid_arg_size);
    require_true(k.set(4, b) == cl::invalid_arg_size && !k.ready());
  }
  constexpr compute_range range{ 1, { 2 }, { 2 } };
  constexpr local_memory small{ 2 * sizeof(u32) };
  // Each pair fits, but two large allocations would exceed the device budget.
  const usize bytes = static_cast<usize>(dev.info().limits.local_bytes);
  const local_memory large{ bytes / 8 * 5 };
  const auto last = static_cast<u32>(large.bytes / sizeof(u32) - 1);
  const api::cl_uint2 left{ { last, 1 } }, right{ { 1, last } };
  check(k.set(0, b));
  check(k.set(1, a));
  check(k.set(2, small));
  check(k.set(3, large));
  check(k.set(4, right));
  require_true(k.set(2, large) == cl::invalid_arg_size && k.ready());
  k.release_buffers();
  require_true(!k.ready() && k.set(0, usize{}) == cl::invalid_arg_size);
  check(k.set(0, b));
  check(k.set(1, a));
  check(dev.enqueue(k, range));
  k.release_arguments();
  k.release_arguments();
  require_true(!k.ready() && k.set(3, a) == cl::invalid_arg_size && k.set(4, 1u) == cl::invalid_arg_size);
  check(k.set(2, large));
  require_true(k.set(3, large) == cl::invalid_arg_size);
  check(dev.read(b, result, sizeof(result)));
  require_true(result[0] == 21 && result[1] == 23);

  micron::parallel::gpu::plan<u32, 2> plan(dev);
  const auto before = dev.stats().dispatches;
  check(plan.launch<binding_source>("mc_bind", 2, b, a, small, large, right));
  check(plan.launch<binding_source>("mc_bind", 2, b, a, large, small, left));
  require_true(plan.launch<binding_source>("mc_bind", 2, b, a, large, large, left) == cl::invalid_arg_size);
  check(dev.fill(b, 0u, sizeof(result)));
  check(plan.launch<binding_source>("mc_bind", 2, b, a, small, large, right));
  check(dev.read(b, result, sizeof(result)));
  require_true(dev.stats().dispatches == before + 3 && result[0] == 21 && result[1] == 23);
  sb::end_test_case();
}

template<u32 Rows, u32 In, u32 Hidden, u32 Out>
void
replay(cl::device &dev, const cl::program &program)
{
  sb::test_case("resident three kernel sequence");
  device_buffer<cl::device, f32> x, h, y, w1, w2;
  check(x.allocate(dev, Rows * In, buffer_access::read_only));
  check(h.allocate(dev, Rows * Hidden));
  check(y.allocate(dev, Rows * Out, buffer_access::write_only));
  check(w1.allocate(dev, (In + 1) * Hidden, buffer_access::read_only));
  check(w2.allocate(dev, (Hidden + 1) * Out, buffer_access::read_only));
  f32 first[(In + 1) * Hidden]{}, second[(Hidden + 1) * Out]{}, input[Rows * In]{}, result[Rows * Out]{};
  for ( u32 j = 0; j < w1.size(); ++j ) first[j] = static_cast<f32>(static_cast<i32>(j % 13) - 6) / 8;
  for ( u32 j = 0; j < w2.size(); ++j ) second[j] = static_cast<f32>(static_cast<i32>(j % 7) - 3) / 4;
  check(w1.write(dev, first, w1.size()));
  check(w2.write(dev, second, w2.size()));
  constexpr auto pad = [](usize n) { return (n + 3) & ~static_cast<usize>(3); };
  constexpr compute_range first_grid{ 2, { pad(Hidden), pad(Rows) }, { 4, 4 } };
  constexpr compute_range relu_grid{ 1, { pad(Hidden * Rows) }, { 4 } };
  constexpr compute_range last_grid{ 2, { pad(Out), pad(Rows) }, { 4, 4 } };
  device_sequence<cl::device, 3, 6> pipeline;
  require_true(pipeline.append(dev, program, "mc_transform", first_grid, x.storage()) && !pipeline.size());
  check(pipeline.append(dev, program, "mc_transform", first_grid, x.storage(), w1.storage(), h.storage(), Rows, Hidden, In));
  require_true(pipeline.append(dev, program, "mc_clamp_zero", {}, h.storage(), Rows * Hidden) && pipeline.size() == 1);
  require_true(pipeline.enqueue(dev) && !pipeline.ready());
  check(pipeline.append(dev, program, "mc_clamp_zero", relu_grid, h.storage(), Rows * Hidden));
  check(pipeline.append(dev, program, "mc_transform", last_grid, h.storage(), w2.storage(), y.storage(), Rows, Out, Hidden));
  require_true(pipeline.ready() && pipeline.append(dev, program, "mc_clamp_zero", relu_grid, h.storage(), Rows * Hidden));
  check(pipeline.set(1, 1, Rows * Hidden));
  require_true(pipeline.set(3, 1, 1u) != 0);

  w1.reset();
  w2.reset();
  h.reset();
  constexpr u32 passes = 12;
  const auto base = dev.stats();
  u64 ns{};
  for ( u32 t = 0; t < passes; ++t ) {
    for ( u32 i = 0; i < Rows * In; ++i ) input[i] = static_cast<f32>(static_cast<i32>((i * 3 + t * 11) % 17) - 8) / 4;
    cl::event done;
    check(x.write(dev, input, Rows * In));
    check(pipeline.enqueue(dev, &done));
    require_true(pipeline.enqueue(dev, &done) && dev.stats().dispatches == base.dispatches + 3 * (t + 1));
    check(y.read(dev, result, Rows * Out));
    if ( dev.info().limits.profiling ) {
      u64 elapsed{};
      check(done.duration_ns(elapsed));
      ns += elapsed;
    }
    for ( u32 row = 0; row < Rows; ++row ) {
      f32 mid[Hidden]{};
      for ( u32 c = 0; c < Hidden; ++c ) {
        f32 sum = first[In * Hidden + c];
        for ( u32 j = 0; j < In; ++j ) sum += input[row * In + j] * first[c * In + j];
        mid[c] = sum > 0 ? sum : 0;
      }
      for ( u32 c = 0; c < Out; ++c ) {
        f32 sum = second[Hidden * Out + c];
        for ( u32 j = 0; j < Hidden; ++j ) sum += mid[j] * second[c * Hidden + j];
        if ( result[row * Out + c] != sum )
          sb::print("mismatch at ", t, " ", row, " ", c, " expected ", sum, " got ", result[row * Out + c]);
        require_true(result[row * Out + c] == sum);
      }
    }
  }
  const auto &totals = dev.stats();
  require_true(totals.allocations == base.allocations && totals.allocated_bytes == base.allocated_bytes);
  require_true(totals.uploaded_bytes - base.uploaded_bytes == passes * sizeof(input));
  require_true(totals.downloaded_bytes - base.downloaded_bytes == passes * sizeof(result));
  require_true(totals.blocking_calls - base.blocking_calls == passes * 2);
  sb::print("rows ", Rows, " dispatches ", totals.dispatches - base.dispatches, " upload bytes ",
            totals.uploaded_bytes - base.uploaded_bytes, " read bytes ", totals.downloaded_bytes - base.downloaded_bytes,
            " final kernel total ns ", ns);
  pipeline.reset();
  require_true(!pipeline.size() && pipeline.enqueue(dev));
  sb::end_test_case();
}

void
image_format(const cl::device &dev)
{
  namespace api = cl::api;
  api::cl_bool supported{};
  check(api::clGetDeviceInfo(dev.native_device(), api::value::cl_device_image_support, sizeof(supported), &supported, nullptr));
  if ( !supported ) return;
  sb::test_case("native image formats and descriptors");
  constexpr auto flags = api::value::cl_mem_read_write;
  constexpr auto type = api::value::cl_mem_object_image2d;
  api::cl_image_format format{};
  u32 count{};
  check(api::clGetSupportedImageFormats(dev.native_context(), flags, type, 1, &format, &count));
  require_true(count != 0);
  api::cl_image_desc desc{};
  desc.image_type = type;
  desc.image_width = desc.image_height = 2;
  i32 error{};
  auto image = api::clCreateImage(dev.native_context(), flags, &format, &desc, nullptr, &error);
  check(error);
  require_true(image != nullptr);
  api::cl_image_format result{};
  check(api::clGetImageInfo(image, api::value::cl_image_format, sizeof(result), &result, nullptr));
  check(api::clReleaseMemObject(image));
  require_true(result.image_channel_order == format.image_channel_order
               && result.image_channel_data_type == format.image_channel_data_type);
  sb::print("native opencl image formats ", count);
  sb::end_test_case();
}

void
compilation(cl::device &dev, const cl::program &source_program)
{
  sb::test_case("device binaries and platform extension lookup");
  namespace api = cl::api;
  cl::extensions names;
  usize bytes{};
  check(names.load(dev.native_device(), nullptr, 0, &bytes));
  require_true(bytes >= 2);
  micron::vector<char, micron::allocator_serial<>, false> storage(bytes, char{});
  require_true(names.load(dev.native_device(), storage.data(), bytes - 1) == cl::invalid_value);
  check(names.load(dev.native_device(), storage.data(), bytes));
  require_true(!names.device_supports(nullptr) && !names.device_supports("") && !names.device_supports("cl_khr"));
  require_true(!names.platform_supports("cl_khr_ic") && !names.device_supports("cl_khr_fp16 "));
  const auto create_queue = names.resolve(api::clCreateCommandQueueWithPropertiesKHR);
  require_true(static_cast<bool>(create_queue) == names.device_supports("cl_khr_create_command_queue"));
  if ( create_queue ) {
    i32 status{};
    auto queue = create_queue(dev.native_context(), dev.native_device(), nullptr, &status);
    check(status);
    require_true(queue != nullptr);
    check(api::clReleaseCommandQueue(queue));
  }
  cl::program loaded;
  require_true(dev.build_binary(loaded, nullptr, 0) == cl::invalid_value);
  check(source_program.binary(nullptr, 0, &bytes));
  require_true(bytes > 1);
  micron::vector<u8, micron::allocator_serial<>, false> binary(bytes, u8{});
  require_true(source_program.binary(binary.data(), bytes - 1) == cl::invalid_value);
  check(source_program.binary(binary.data(), bytes));
  check(dev.build_binary(loaded, binary.data(), bytes));
  cl::buffer data;
  check(dev.allocate(data, 4));
  cl::kernel<2> k;
  check(dev.create(k, loaded, "mc_clamp_zero"));
  check(k.set(0, data));
  check(k.set(1, 1u));
  loaded.reset();
  f32 f = -7;
  check(dev.write(data, &f, sizeof(f)));
  check(dev.enqueue(k, { 1, { 1 }, { 1 } }));
  check(dev.read(data, &f, sizeof(f)));
  require_true(f == 0);

  const auto suggest = names.resolve(api::clGetKernelSuggestedLocalWorkSizeKHR);
  require_true(static_cast<bool>(suggest) == names.device_supports("cl_khr_suggested_local_work_size"));
  if ( suggest ) {
    const usize global = 64;
    usize local{};
    check(suggest(dev.native_queue(), k.native_handle(), 1, nullptr, &global, &local));
    require_true(local && local <= k.group_limit());
  }
  k.reset();
  check(dev.create(k, source_program, "mc_vector"));
  check(k.set(0, data));
  check(k.set(1, api::cl_uint3{ { 5, 6, 7, 0 } }));
  check(dev.enqueue(k, { 1, { 1 }, { 1 } }));
  u32 sum{};
  check(dev.read(data, &sum, sizeof(sum)));
  require_true(sum == 38);

  const auto create_il = names.resolve(api::clCreateProgramWithILKHR);
  require_true(static_cast<bool>(create_il) == names.device_supports("cl_khr_il_program"));
  require_true(dev.build_il(loaded, nullptr, 0, nullptr) == cl::invalid_operation);
  sb::print("program binary bytes ", bytes, " khr queue ", static_cast<u32>(static_cast<bool>(create_queue)), " khr suggested size ",
            static_cast<u32>(static_cast<bool>(suggest)), " khr il ", static_cast<u32>(static_cast<bool>(create_il)));
  if ( create_il && dev.info().limits.address_bits == 64 ) {
    // NOTE: spirv one work item writes the unsigned value 42 through its only global pointer
    constexpr u32 store[]{ 0x7230203, 0x10000, 0x70000, 0x9,     0x0,        0x20011,    0x4,     0x20011, 0x6,     0x3000e, 0x2,
                           0x2,       0x6000f, 0x6,     0x1,     0x735f636d, 0x65726f74, 0x0,     0x20013, 0x2,     0x40015, 0x3,
                           0x20,      0x0,     0x40020, 0x4,     0x5,        0x3,        0x40021, 0x5,     0x2,     0x4,     0x4002b,
                           0x3,       0x6,     0x2a,    0x50036, 0x2,        0x1,        0x0,     0x5,     0x30037, 0x4,     0x7,
                           0x200f8,   0x8,     0x5003e, 0x7,     0x6,        0x2,        0x4,     0x100fd, 0x10038 };
    check(dev.build_il(loaded, store, sizeof(store), create_il));
    k.reset();
    check(dev.create(k, loaded, "mc_store"));
    check(k.set(0, data));
    check(dev.enqueue(k, { 1, { 1 }, { 1 } }));
    u32 value{};
    check(dev.read(data, &value, sizeof(value)));
    require_true(value == 42);
  }
  sb::end_test_case();
}

void
run(u32 index, const cl::device_info &info)
{
  const auto &l = info.limits;
  sb::print(info.adapter.name.data(), " gpu ", static_cast<u32>(info.adapter.gpu), " fp16 ", static_cast<u32>(l.fp16), " fp64 ",
            static_cast<u32>(l.fp64), " dot4 ", static_cast<u32>(l.dot_i8x4), " packed ", static_cast<u32>(l.dot_i8x4_packed));
  require_true(info.adapter.name[0] && info.vendor[0] && info.driver[0] && info.version[0]);
  require_true(l.group_size && l.units && l.allocation_bytes && l.global_bytes && l.local_bytes);
  cl::device dev;
  cl::program program;
  require_true(dev.finish() == cl::invalid_queue && dev.open(9999) && !dev.ready());
  check(dev.open(index, l.profiling));
  require_true(dev.open(index) == cl::invalid_operation && dev.info().adapter.gpu == info.adapter.gpu);
  require_true(dev.build(program, nullptr) == cl::invalid_value);
  require_true(dev.build(program, "#error intentional_opencl_build_failure\n") == cl::build_failure && !program.ready());
  usize size{};
  check(program.build_log(nullptr, 0, &size));
  require_true(size > 1);
  micron::vector<char> log(size);
  check(program.build_log(log.data(), size));
  require_true(log[0] && log[size - 1] == 0);
  program.reset();
  check(dev.build(program, source, "-cl-std=CL1.2"));
  memory(dev);
  image_format(dev);
  compilation(dev, program);
  arguments(dev, program, index);
  rebind(dev);
  replay<13, 5, 11, 7>(dev, program);
  replay<16, 8, 16, 8>(dev, program);
  check(dev.finish());
  dev.reset();
  require_true(!dev.ready() && !dev.stats().allocations);

  cl::compute_plan legacy;
  constexpr compute_grid grid{ 1, 4, { 16 } };
  constexpr char fixed[] = "__attribute__((reqd_work_group_size(4,1,1))) kernel void mc_fixed(global uint *x) {}";
  require_true(!legacy.prepare(index, fixed, "missing", grid));
  require_true(!legacy.prepare(index, source, "mc_clamp_zero", grid));
  require_true(!legacy.prepare(index, fixed, "mc_fixed", { 1, 2, { 16 } }));
  require_true(legacy.prepare(index, fixed, "mc_fixed", grid));
}

int
main()
{
  cl::device_info info{};
  require_true(cl::query_device(9999, info) == cl::device_not_found);
  u32 tested{}, gpus{};
  for ( u32 j = 0;; ++j ) {
    i32 status = cl::query_device(j, info);
    if ( status == cl::device_not_found ) break;
    check(status);
    if ( !info.available || !info.compiler || !info.supports_1_2() ) continue;
    run(j, info);
    ++tested;
    gpus += info.adapter.gpu;
  }
  sb::print("tested opencl adapters ", tested, " hardware gpu flags ", gpus);
#ifdef MICRON_TEST_GPU
  require_true(gpus > 0);
#endif
  require_true(tested > 0);
#if defined(MICRON_USE_LOADER_TLS)
  require_true(stamp == 0xc13 && scratch == 7);
  stamp = 0xc14;
  scratch = 8;
#endif
  return 1;
}
