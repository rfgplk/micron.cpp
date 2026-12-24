//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
//
// Verify the instance wire format everywhere. The opt-in Vulkan run traces
// one hit and one miss through a single triangle on each supporting adapter.

#include "../../src/gfx/vk.hpp"
#include "../snowball/snowball.hpp"

using namespace micron::gfx::vk;

static VkAccelerationStructureInstanceKHR
triangle_instance(VkDeviceAddress address)
{
  VkAccelerationStructureInstanceKHR record{};
  for ( u32 j = 0; j < 3; ++j ) record.transform.matrix[j][j] = 1.f;
  record.instanceCustomIndex = 0x123456;
  record.mask = 0x80;
  record.flags = u32(VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR);
  record.accelerationStructureReference = address;
  return record;
}

#if defined(MICRON_VK_RAY_QUERY_SMOKE)
static constexpr unsigned char shader_code[]{
#embed "../../bin/vk_ray_query.spv"
};
static_assert(sizeof(shader_code) % sizeof(u32) == 0);

struct backing {
  memory_allocation allocation;
  buffer data;

  backing(device &d, VkDeviceSize size, buffer_usage usage, bool host = false) : data(d, size, usage | buffer_usage::shader_device_address)
  {
    allocation
        = memory_allocation(d, data.memory_requirements(), host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                            VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT);
    data.bind(allocation);
  }

  void
  upload(const void *src)
  {
    __builtin_memcpy(allocation.map(), src, data.size());
    allocation.flush();
  }
};

static void
run(const physical_device &pd, u32 alignment)
{
  sb::require(alignment && !(alignment & (alignment - 1u)));
  const char *duplicate[]{ VK_KHR_RAY_QUERY_EXTENSION_NAME };
  device d(pd, { .graphics = false,
                 .transfer = false,
                 .present = false,
                 .extra_extensions = duplicate,
                 .extra_extensions_count = 1,
                 .ray_query = true });
  sb::require(d.ray_query_enabled() && d.acceleration_structure_enabled() && d.compute().valid());
  sb::require(vkCreateDeferredOperationKHR && vkDeferredOperationJoinKHR && vkDestroyDeferredOperationKHR);

  constexpr float triangle[]{ -1, -1, 0, 1, -1, 0, 0, 1, 0 };
  backing vertices(d, sizeof(triangle), buffer_usage::acceleration_structure_input, true);
  vertices.upload(triangle);
  VkAccelerationStructureGeometryKHR triangles{};
  triangles.sType = structure_type_of_v<decltype(triangles)>;
  triangles.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
  triangles.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
  auto &tri = triangles.geometry.triangles;
  tri.sType = structure_type_of_v<VkAccelerationStructureGeometryTrianglesDataKHR>;
  tri.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
  tri.vertexData.deviceAddress = vertices.data.device_address();
  tri.vertexStride = sizeof(float) * 3u;
  tri.maxVertex = 2;
  tri.indexType = VK_INDEX_TYPE_NONE_KHR;

  VkAccelerationStructureBuildGeometryInfoKHR bottom{};
  bottom.sType = structure_type_of_v<decltype(bottom)>;
  bottom.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
  bottom.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
  bottom.geometryCount = 1;
  bottom.pGeometries = &triangles;
  const VkAccelerationStructureBuildRangeInfoKHR range{ 1, 0, 0, 0 };
  const auto bs = acceleration_structure::build_sizes(d, bottom, &range.primitiveCount);
  backing bs_store(d, bs.accelerationStructureSize, buffer_usage::acceleration_structure_storage);
  acceleration_structure blas(d, bs_store.data, bottom.type, bs.accelerationStructureSize);
  bottom.dstAccelerationStructure = blas.handle();
  const auto record = triangle_instance(blas.device_address());
  sb::require(record.accelerationStructureReference != 0u);
  {
    device plain(pd, { .graphics = false, .transfer = false, .present = false });
    sb::require(!plain.ray_query_enabled() && !plain.acceleration_structure_enabled());
    sb::require(vkCmdBuildAccelerationStructuresKHR && vkDestroyAccelerationStructureKHR);
    sb::require(blas.device_address() == record.accelerationStructureReference);
  }
  sb::require(vkCmdBuildAccelerationStructuresKHR && vkDestroyAccelerationStructureKHR);

  backing instances(d, sizeof(record), buffer_usage::acceleration_structure_input, true);
  instances.upload(&record);
  VkAccelerationStructureGeometryKHR objects{};
  objects.sType = structure_type_of_v<decltype(objects)>;
  objects.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
  objects.geometry.instances = {};
  objects.geometry.instances.sType = structure_type_of_v<VkAccelerationStructureGeometryInstancesDataKHR>;
  objects.geometry.instances.data.deviceAddress = instances.data.device_address();
  auto top = bottom;
  top.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
  top.pGeometries = &objects;
  top.dstAccelerationStructure = {};
  const auto ts = acceleration_structure::build_sizes(d, top, &range.primitiveCount);
  backing ts_store(d, ts.accelerationStructureSize, buffer_usage::acceleration_structure_storage);
  acceleration_structure tlas(d, ts_store.data, top.type, ts.accelerationStructureSize);
  top.dstAccelerationStructure = tlas.handle();
  const auto bytes = bs.buildScratchSize > ts.buildScratchSize ? bs.buildScratchSize : ts.buildScratchSize;
  backing scratch(d, bytes + alignment, buffer_usage::storage);
  const VkDeviceAddress mask = alignment - 1u;
  top.scratchData.deviceAddress = bottom.scratchData.deviceAddress = (scratch.data.device_address() + mask) & ~mask;

  backing output(d, 2 * sizeof(u32), buffer_usage::storage, true);
  const u32 zeros[2]{};
  output.upload(zeros);
  const VkDescriptorSetLayoutBinding bindings[]{ { 0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, VK_SHADER_STAGE_COMPUTE_BIT,
                                                   nullptr },
                                                 { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr } };
  const VkDescriptorPoolSize slots[]{ { bindings[0].descriptorType, 1 }, { bindings[1].descriptorType, 1 } };
  descriptor_set_layout layout(d, bindings, 2);
  const auto raw_layout = layout.handle();
  descriptor_pool pool(d, 1, slots, 2);
  descriptor_set set;
  pool.allocate(&raw_layout, 1, &set);
  set.write_acceleration_structure(0, tlas.handle());
  set.write_buffer(1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, output.data.handle());
  VkPipelineLayoutCreateInfo pli{};
  pli.sType = structure_type_of_v<decltype(pli)>;
  pli.setLayoutCount = 1;
  pli.pSetLayouts = &raw_layout;
  pipeline_layout pl(d, pli);
  u32 words[sizeof(shader_code) / sizeof(u32)];
  __builtin_memcpy(words, shader_code, sizeof(words));
  shader_module module(d, words, sizeof(words));
  VkComputePipelineCreateInfo ci{};
  ci.sType = structure_type_of_v<decltype(ci)>;
  ci.stage.sType = structure_type_of_v<VkPipelineShaderStageCreateInfo>;
  ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  ci.stage.module = module.handle();
  ci.stage.pName = "main";
  ci.layout = pl.handle();
  pipeline compute(d, ci);

  command_pool commands(d, d.compute_family());
  command_buffer cb;
  commands.allocate(VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1, &cb);
  cb.begin();
  auto barrier = [&](VkPipelineStageFlags src, VkAccessFlags writes, VkPipelineStageFlags dst, VkAccessFlags reads) {
    VkMemoryBarrier m{};
    m.sType = structure_type_of_v<decltype(m)>;
    m.srcAccessMask = writes;
    m.dstAccessMask = reads;
    cb.pipeline_barrier(src, dst, {}, &m, 1, nullptr, 0, nullptr, 0);
  };
  constexpr auto build = VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
  constexpr auto read = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
  constexpr auto write = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
  cb.build_acceleration_structure(bottom, &range);
  barrier(build, write | read, build, read | write);
  cb.build_acceleration_structure(top, &range);
  barrier(build, write, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, read);
  cb.bind_pipeline(VK_PIPELINE_BIND_POINT_COMPUTE, compute.handle());
  const auto raw_set = set.handle();
  cb.bind_descriptor_sets(VK_PIPELINE_BIND_POINT_COMPUTE, pl.handle(), 0, &raw_set, 1);
  cb.dispatch(1, 1, 1);
  barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
  cb.end();
  auto queue = d.compute();
  VkSubmitInfo submit{};
  submit.sType = structure_type_of_v<decltype(submit)>;
  const auto raw_cb = cb.handle();
  submit.commandBufferCount = 1;
  submit.pCommandBuffers = &raw_cb;
  queue.submit(&submit, 1);
  queue.wait_idle();
  output.allocation.invalidate();
  const auto ids = static_cast<const u32 *>(output.allocation.mapped_ptr());
  sb::require(ids[0] == record.instanceCustomIndex && ids[1] == ~0u);
  sb::print("ray query passed on ", pd.properties().deviceName, "\n");
}
#endif

int
main()
{
  sb::test_case("packed instance indices, masks, flags and address");
  auto record = triangle_instance(0x1020304050607080ull);
  record.instanceShaderBindingTableRecordOffset = 0xabcdef;
  u32 words[16]{};
  __builtin_memcpy(words, &record, sizeof(words));
  sb::require(words[12] == 0x80123456u && words[13] == 0x01abcdefu && words[14] == 0x50607080u && words[15] == 0x10203040u);
  sb::end_test_case();
#if defined(MICRON_VK_RAY_QUERY_SMOKE)
  sb::test_case("Vulkan triangle and instance traversal");
  u32 tested = 0;
  constexpr u32 versions[]{ VK_API_VERSION_1_3, VK_API_VERSION_1_2 };
  for ( u32 version : versions ) {
    instance host({ .api_version = version, .surface = false });
    for ( const auto &pd : host.enumerate_physical_devices() ) {
      const auto support = pd.ray_query_support();
      if ( !support.ray_query ) continue;
      run(pd, support.properties.minAccelerationStructureScratchOffsetAlignment);
      ++tested;
    }
  }
  if ( !tested ) sb::print("SKIPPED no adapter supports Vulkan ray queries\n");
  sb::end_test_case();
#endif
  return 1;
}
