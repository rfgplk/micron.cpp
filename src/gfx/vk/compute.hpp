//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../compute.hpp"
#include "__bits/__vk_enums.hpp"
#include "__bits/__vk_protos.hpp"

// use loader trampolines so independent plans never replace global device slots
namespace micron::gfx::vk::__compute
{
extern micron::remove_pointer_t<PFN_vkCreateInstance> CreateInstance __asm__("vkCreateInstance");
extern micron::remove_pointer_t<PFN_vkDestroyInstance> DestroyInstance __asm__("vkDestroyInstance");
extern micron::remove_pointer_t<PFN_vkEnumeratePhysicalDevices> EnumeratePhysicalDevices __asm__("vkEnumeratePhysicalDevices");
extern micron::remove_pointer_t<PFN_vkGetPhysicalDeviceQueueFamilyProperties>
    GetPhysicalDeviceQueueFamilyProperties __asm__("vkGetPhysicalDeviceQueueFamilyProperties");
extern micron::remove_pointer_t<PFN_vkGetPhysicalDeviceProperties> GetPhysicalDeviceProperties __asm__("vkGetPhysicalDeviceProperties");
extern micron::remove_pointer_t<PFN_vkGetPhysicalDeviceMemoryProperties>
    GetPhysicalDeviceMemoryProperties __asm__("vkGetPhysicalDeviceMemoryProperties");
extern micron::remove_pointer_t<PFN_vkCreateDevice> CreateDevice __asm__("vkCreateDevice");
extern micron::remove_pointer_t<PFN_vkDestroyDevice> DestroyDevice __asm__("vkDestroyDevice");
extern micron::remove_pointer_t<PFN_vkGetDeviceQueue> GetDeviceQueue __asm__("vkGetDeviceQueue");
extern micron::remove_pointer_t<PFN_vkCreateBuffer> CreateBuffer __asm__("vkCreateBuffer");
extern micron::remove_pointer_t<PFN_vkDestroyBuffer> DestroyBuffer __asm__("vkDestroyBuffer");
extern micron::remove_pointer_t<PFN_vkGetBufferMemoryRequirements> GetBufferMemoryRequirements __asm__("vkGetBufferMemoryRequirements");
extern micron::remove_pointer_t<PFN_vkAllocateMemory> AllocateMemory __asm__("vkAllocateMemory");
extern micron::remove_pointer_t<PFN_vkFreeMemory> FreeMemory __asm__("vkFreeMemory");
extern micron::remove_pointer_t<PFN_vkMapMemory> MapMemory __asm__("vkMapMemory");
extern micron::remove_pointer_t<PFN_vkUnmapMemory> UnmapMemory __asm__("vkUnmapMemory");
extern micron::remove_pointer_t<PFN_vkBindBufferMemory> BindBufferMemory __asm__("vkBindBufferMemory");
extern micron::remove_pointer_t<PFN_vkCreateDescriptorSetLayout> CreateDescriptorSetLayout __asm__("vkCreateDescriptorSetLayout");
extern micron::remove_pointer_t<PFN_vkDestroyDescriptorSetLayout> DestroyDescriptorSetLayout __asm__("vkDestroyDescriptorSetLayout");
extern micron::remove_pointer_t<PFN_vkCreateDescriptorPool> CreateDescriptorPool __asm__("vkCreateDescriptorPool");
extern micron::remove_pointer_t<PFN_vkDestroyDescriptorPool> DestroyDescriptorPool __asm__("vkDestroyDescriptorPool");
extern micron::remove_pointer_t<PFN_vkAllocateDescriptorSets> AllocateDescriptorSets __asm__("vkAllocateDescriptorSets");
extern micron::remove_pointer_t<PFN_vkUpdateDescriptorSets> UpdateDescriptorSets __asm__("vkUpdateDescriptorSets");
extern micron::remove_pointer_t<PFN_vkCreatePipelineLayout> CreatePipelineLayout __asm__("vkCreatePipelineLayout");
extern micron::remove_pointer_t<PFN_vkDestroyPipelineLayout> DestroyPipelineLayout __asm__("vkDestroyPipelineLayout");
extern micron::remove_pointer_t<PFN_vkCreateShaderModule> CreateShaderModule __asm__("vkCreateShaderModule");
extern micron::remove_pointer_t<PFN_vkDestroyShaderModule> DestroyShaderModule __asm__("vkDestroyShaderModule");
extern micron::remove_pointer_t<PFN_vkCreateComputePipelines> CreateComputePipelines __asm__("vkCreateComputePipelines");
extern micron::remove_pointer_t<PFN_vkDestroyPipeline> DestroyPipeline __asm__("vkDestroyPipeline");
extern micron::remove_pointer_t<PFN_vkCreateCommandPool> CreateCommandPool __asm__("vkCreateCommandPool");
extern micron::remove_pointer_t<PFN_vkDestroyCommandPool> DestroyCommandPool __asm__("vkDestroyCommandPool");
extern micron::remove_pointer_t<PFN_vkAllocateCommandBuffers> AllocateCommandBuffers __asm__("vkAllocateCommandBuffers");
extern micron::remove_pointer_t<PFN_vkBeginCommandBuffer> BeginCommandBuffer __asm__("vkBeginCommandBuffer");
extern micron::remove_pointer_t<PFN_vkCmdPipelineBarrier> CmdPipelineBarrier __asm__("vkCmdPipelineBarrier");
extern micron::remove_pointer_t<PFN_vkCmdBindPipeline> CmdBindPipeline __asm__("vkCmdBindPipeline");
extern micron::remove_pointer_t<PFN_vkCmdBindDescriptorSets> CmdBindDescriptorSets __asm__("vkCmdBindDescriptorSets");
extern micron::remove_pointer_t<PFN_vkCmdDispatch> CmdDispatch __asm__("vkCmdDispatch");
extern micron::remove_pointer_t<PFN_vkEndCommandBuffer> EndCommandBuffer __asm__("vkEndCommandBuffer");
extern micron::remove_pointer_t<PFN_vkQueueSubmit> QueueSubmit __asm__("vkQueueSubmit");
extern micron::remove_pointer_t<PFN_vkQueueWaitIdle> QueueWaitIdle __asm__("vkQueueWaitIdle");
extern micron::remove_pointer_t<PFN_vkDeviceWaitIdle> DeviceWaitIdle __asm__("vkDeviceWaitIdle");

// failed create calls can leave their output undefined
template<class H, class Fn, class... A>
bool
create(H &handle, Fn fn, A... args) noexcept
{
  H h{};
  if ( fn(args..., nullptr, &h) != VK_SUCCESS ) return false;
  handle = h;
  return true;
}

struct instance {
  VkInstance handle{};
  instance() = default;
  instance(const instance &) = delete;
  instance &operator=(const instance &) = delete;

  ~instance()
  {
    if ( handle ) DestroyInstance(handle, nullptr);
  }

  VkPhysicalDevice
  find(u32 index, compute_adapter &info, VkPhysicalDeviceLimits &limits, u32 &family) noexcept
  {
    info = {};
    if ( handle || index >= 32 ) return nullptr;
    VkInstanceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    if ( !create(handle, CreateInstance, &ci) ) return nullptr;
    micron::aggregate_array<VkPhysicalDevice, 32> devices{};
    u32 n = devices.size();
    auto r = EnumeratePhysicalDevices(handle, &n, devices.data());
    if ( (r != VK_SUCCESS && r != VK_INCOMPLETE) || index >= n ) return nullptr;
    auto pd = devices[index];
    VkPhysicalDeviceProperties props{};
    GetPhysicalDeviceProperties(pd, &props);
    micron::aggregate_array<VkQueueFamilyProperties, 32> families{};
    n = families.size();
    GetPhysicalDeviceQueueFamilyProperties(pd, &n, families.data());
    for ( u32 j = 0; j < n; ++j )
      if ( families[j].queueCount && (families[j].queueFlags & VK_QUEUE_COMPUTE_BIT) ) {
        family = j;
        limits = props.limits;
        info.name = props.deviceName;
        info.gpu = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU || props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU
                   || props.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU;
        return pd;
      }
    return nullptr;
  }
};
};      // namespace micron::gfx::vk::__compute

namespace micron::gfx::vk
{
inline bool
compute_device(u32 index, compute_adapter &info) noexcept
{
  __compute::instance host;
  VkPhysicalDeviceLimits limits{};
  u32 family{};
  return host.find(index, info, limits, family) != nullptr;
}

// one synchronous single caller plan owns all resources for a fixed dispatch
class compute_plan
{
  __compute::instance host;
  VkDevice device{};
  VkQueue queue{};
  VkDescriptorSetLayout layout{};
  VkDescriptorPool descriptors{};
  VkPipelineLayout pl{};
  VkPipeline pipeline{};
  VkShaderModule shader{};
  VkCommandPool commands{};
  VkCommandBuffer cmd{};

  struct binding {
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    void *mapped{};
    usize bytes{};
  };

  micron::aggregate_array<binding, 4> buffers{};

  bool ready{};

  bool
  allocate(binding &b, usize bytes, const VkPhysicalDeviceMemoryProperties &props, bool readback) noexcept
  {
    using namespace __compute;
    VkBufferCreateInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bi.size = bytes;
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    if ( !create(b.buffer, CreateBuffer, device, &bi) ) return false;
    VkMemoryRequirements req{};
    GetBufferMemoryRequirements(device, b.buffer, &req);
    VkMemoryAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ai.allocationSize = req.size;
    // reading uncached device memory from the host can serialize every load
    // prefer host cached mappings for readback and device local mappings otherwise
    const auto preferred = readback ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    for ( u32 pass = 0; pass < 2; ++pass )
      for ( u32 j = 0; j < props.memoryTypeCount; ++j ) {
        auto flags = props.memoryTypes[j].propertyFlags;
        if ( !(req.memoryTypeBits & (1u << j)) || !(flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
             || !(flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) || static_cast<bool>(flags & preferred) != (pass == 0) )
          continue;
        ai.memoryTypeIndex = j;
        if ( !create(b.memory, AllocateMemory, device, &ai) ) continue;
        void *ptr{};
        if ( BindBufferMemory(device, b.buffer, b.memory, 0) != VK_SUCCESS
             || MapMemory(device, b.memory, 0, bytes, {}, &ptr) != VK_SUCCESS )
          return false;
        b.mapped = ptr;
        b.bytes = bytes;
        return true;
      }
    return false;
  }

public:
  compute_plan() = default;
  compute_plan(const compute_plan &) = delete;
  compute_plan &operator=(const compute_plan &) = delete;

  ~compute_plan() { reset(); }

  void
  reset() noexcept
  {
    using namespace __compute;
    if ( device ) {
      DeviceWaitIdle(device);
      if ( commands ) DestroyCommandPool(device, commands, nullptr);
      if ( pipeline ) DestroyPipeline(device, pipeline, nullptr);
      if ( shader ) DestroyShaderModule(device, shader, nullptr);
      if ( pl ) DestroyPipelineLayout(device, pl, nullptr);
      if ( descriptors ) DestroyDescriptorPool(device, descriptors, nullptr);
      if ( layout ) DestroyDescriptorSetLayout(device, layout, nullptr);
      for ( auto &b : buffers ) {
        if ( b.mapped ) UnmapMemory(device, b.memory);
        if ( b.buffer ) DestroyBuffer(device, b.buffer, nullptr);
        if ( b.memory ) FreeMemory(device, b.memory, nullptr);
      }
      DestroyDevice(device, nullptr);
    }
    if ( host.handle ) DestroyInstance(host.handle, nullptr);
    host.handle = {};
    device = {};
    queue = {};
    layout = {};
    descriptors = {};
    pl = {};
    pipeline = {};
    shader = {};
    commands = {};
    cmd = {};
    for ( auto &b : buffers ) b = {};
    ready = false;
  }

  // supply trusted spirv with a matching local size and storage buffer bindings
  bool
  prepare(u32 index, const u32 *words, usize word_count, compute_grid grid) noexcept
  {
    return prepare_with_readback(index, words, word_count, grid, 0);
  }

  // each set bit requests cached host reads for the corresponding storage binding
  bool
  prepare_with_readback(u32 index, const u32 *words, usize word_count, compute_grid grid, u32 mask) noexcept
  {
    using namespace __compute;
    const u32 n = grid.count();
    if ( mask >> n ) return false;
    if ( host.handle || !n || !words || word_count < 5 || word_count > micron::numeric_limits<usize>::max() / sizeof(u32)
         || words[0] != 0x07230203 )
      return false;
    compute_adapter info{};
    VkPhysicalDeviceLimits limits{};
    u32 family{};
    auto pd = host.find(index, info, limits, family);
    if ( !pd || grid.groups > limits.maxComputeWorkGroupCount[0] || grid.local > limits.maxComputeWorkGroupSize[0]
         || grid.local > limits.maxComputeWorkGroupInvocations || n > limits.maxPerStageDescriptorStorageBuffers
         || n > limits.maxDescriptorSetStorageBuffers )
      return false;
    for ( u32 j = 0; j < n; ++j )
      if ( grid.bytes[j] > limits.maxStorageBufferRange ) return false;
    float priority = 1;
    VkDeviceQueueCreateInfo qi{};
    qi.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qi.queueFamilyIndex = family;
    qi.queueCount = 1;
    qi.pQueuePriorities = &priority;
    VkDeviceCreateInfo di{};
    di.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    if ( !create(device, CreateDevice, pd, &di) ) return false;
    GetDeviceQueue(device, family, 0, &queue);
    VkPhysicalDeviceMemoryProperties memory{};
    GetPhysicalDeviceMemoryProperties(pd, &memory);
    micron::aggregate_array<VkDescriptorSetLayoutBinding, 4> bindings{};
    for ( u32 j = 0; j < n; ++j ) {
      if ( !allocate(buffers[j], grid.bytes[j], memory, mask & (1u << j)) ) return false;
      bindings[j] = { j, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
    }
    VkDescriptorSetLayoutCreateInfo li{};
    li.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    li.bindingCount = n;
    li.pBindings = bindings.data();
    if ( !create(layout, CreateDescriptorSetLayout, device, &li) ) return false;
    VkDescriptorPoolSize slots{ VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, n };
    VkDescriptorPoolCreateInfo pi{};
    pi.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pi.maxSets = 1;
    pi.poolSizeCount = 1;
    pi.pPoolSizes = &slots;
    if ( !create(descriptors, CreateDescriptorPool, device, &pi) ) return false;
    VkDescriptorSet set{};
    VkDescriptorSetAllocateInfo si{};
    si.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    si.descriptorPool = descriptors;
    si.descriptorSetCount = 1;
    si.pSetLayouts = &layout;
    if ( AllocateDescriptorSets(device, &si, &set) != VK_SUCCESS ) return false;
    for ( u32 j = 0; j < n; ++j ) {
      VkDescriptorBufferInfo range{ buffers[j].buffer, 0, grid.bytes[j] };
      VkWriteDescriptorSet w{};
      w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      w.dstSet = set;
      w.dstBinding = j;
      w.descriptorCount = 1;
      w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
      w.pBufferInfo = &range;
      UpdateDescriptorSets(device, 1, &w, 0, nullptr);
    }
    VkPipelineLayoutCreateInfo pli{};
    pli.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &layout;
    if ( !create(pl, CreatePipelineLayout, device, &pli) ) return false;
    VkShaderModuleCreateInfo mi{};
    mi.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    mi.codeSize = 4 * word_count;
    mi.pCode = words;
    if ( !create(shader, CreateShaderModule, device, &mi) ) return false;
    VkComputePipelineCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.stage.module = shader;
    ci.stage.pName = "main";
    ci.layout = pl;
    if ( !create(pipeline, CreateComputePipelines, device, VkPipelineCache{}, 1, &ci) ) return false;
    VkCommandPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool.queueFamilyIndex = family;
    if ( !create(commands, CreateCommandPool, device, &pool) ) return false;
    VkCommandBufferAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool = commands;
    ai.commandBufferCount = 1;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    if ( AllocateCommandBuffers(device, &ai, &cmd) != VK_SUCCESS ) return false;
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    if ( BeginCommandBuffer(cmd, &begin) != VK_SUCCESS ) return false;
    CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set, 0, nullptr);
    CmdDispatch(cmd, grid.groups, 1, 1);
    VkMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    barrier.dstAccessMask = VkAccessFlags(VK_ACCESS_HOST_READ_BIT) | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                       VkPipelineStageFlags(VK_PIPELINE_STAGE_HOST_BIT) | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, {}, 1, &barrier, 0, nullptr,
                       0, nullptr);
    ready = EndCommandBuffer(cmd) == VK_SUCCESS;
    return ready;
  }

  bool
  write(u32 slot, const void *src, usize bytes, usize offset = 0) noexcept
  {
    if ( !ready || slot >= buffers.size() || !src || !bytes || offset > buffers[slot].bytes || bytes > buffers[slot].bytes - offset )
      return false;
    __builtin_memcpy(static_cast<u8 *>(buffers[slot].mapped) + offset, src, bytes);
    return true;
  }

  bool
  read(u32 slot, void *dst, usize bytes, usize offset = 0) const noexcept
  {
    if ( !ready || slot >= buffers.size() || !dst || !bytes || offset > buffers[slot].bytes || bytes > buffers[slot].bytes - offset )
      return false;
    __builtin_memcpy(dst, static_cast<const u8 *>(buffers[slot].mapped) + offset, bytes);
    return true;
  }

  bool
  run() noexcept
  {
    if ( !ready ) return false;
    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    ready = __compute::QueueSubmit(queue, 1, &submit, {}) == VK_SUCCESS && __compute::QueueWaitIdle(queue) == VK_SUCCESS;
    return ready;
  }
};
};      // namespace micron::gfx::vk
