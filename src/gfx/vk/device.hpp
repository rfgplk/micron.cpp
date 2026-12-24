//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../except.hpp"
#include "../../types.hpp"

#include "allocator.hpp"
#include "errors.hpp"
#include "hints.hpp"
#include "loader.hpp"
#include "physical_device.hpp"
#include "queue.hpp"
#include "surface.hpp"
#include "vulkan.hpp"

namespace micron
{
namespace gfx
{
namespace vk
{

inline constexpr u32 max_unique_queue_families = 4;
inline constexpr u32 max_device_extensions = 32;

// ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
// vk::device
class device
{
private:
  VkDevice __h = nullptr;
  physical_device __pd;
  queue __graphics;
  queue __compute;
  queue __transfer;
  queue __present;
  u32 __graphics_family = ~0u;
  u32 __compute_family = ~0u;
  u32 __transfer_family = ~0u;
  u32 __present_family = ~0u;
  bool __acceleration_structure{};
  bool __ray_query{};

  static u32
  __add_unique(u32 *out, u32 n, u32 family) noexcept
  {
    if ( family == ~0u ) return n;
    for ( u32 i = 0; i < n; ++i ) {
      if ( out[i] == family ) return n;
    }
    out[n] = family;
    return n + 1;
  }

public:
  ~device() { reset(); }

  device() = default;

  device(const physical_device &pd, const device_hints &h, const surface *surf = nullptr) : __pd(pd)
  {
    if ( !pd.valid() ) throw except::logic_error("vk::device: invalid physical_device");
    if ( !vkCreateDevice || !vkGetDeviceProcAddr ) throw except::library_error("vk::device: unresolved instance commands");

    VkQueueFlags gfx_req{}, cmp_req{}, xfer_req{};
    if ( h.graphics ) gfx_req |= VK_QUEUE_GRAPHICS_BIT;
    if ( h.compute ) cmp_req |= VK_QUEUE_COMPUTE_BIT;
    if ( h.transfer ) xfer_req |= VK_QUEUE_TRANSFER_BIT;

    if ( h.graphics ) __graphics_family = pd.select_queue_family(gfx_req);
    if ( h.compute ) __compute_family = pd.select_queue_family(cmp_req);
    if ( h.transfer ) __transfer_family = pd.select_queue_family(xfer_req);
    if ( h.present && surf && surf->valid() ) __present_family = pd.select_queue_family(VkQueueFlags{}, surf->handle());

    u32 unique_families[max_unique_queue_families];
    u32 unique_n = 0;
    unique_n = __add_unique(unique_families, unique_n, __graphics_family);
    unique_n = __add_unique(unique_families, unique_n, __compute_family);
    unique_n = __add_unique(unique_families, unique_n, __transfer_family);
    unique_n = __add_unique(unique_families, unique_n, __present_family);
    if ( unique_n == 0 ) throw except::logic_error("vk::device: no requested capability could be satisfied");

    VkDeviceQueueCreateInfo queue_cis[max_unique_queue_families]{};
    const float priority = 1.0f;
    for ( u32 i = 0; i < unique_n; ++i ) {
      queue_cis[i].sType = structure_type_of_v<VkDeviceQueueCreateInfo>;
      queue_cis[i].queueFamilyIndex = unique_families[i];
      queue_cis[i].queueCount = 1;
      queue_cis[i].pQueuePriorities = &priority;
    }

    const char *exts[max_device_extensions];
    u32 num_exts = 0;
    auto enable = [&](const char *name) {
      if ( !name ) throw except::logic_error("vk::device: null extension name");
      for ( u32 j = 0; j < num_exts; ++j )
        if ( micron::strcmp(exts[j], name) == 0 ) return;
      if ( num_exts == max_device_extensions ) throw except::logic_error("vk::device: too many extensions");
      exts[num_exts++] = name;
    };
    if ( h.present && surf && surf->valid() ) enable(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    if ( h.extra_extensions_count && !h.extra_extensions ) throw except::logic_error("vk::device: missing extension list");
    for ( usize i = 0; i < h.extra_extensions_count; ++i ) enable(h.extra_extensions[i]);

    VkPhysicalDeviceVulkan13Features vk13 = h.required_vk13_features;
    vk13.sType = structure_type_of_v<VkPhysicalDeviceVulkan13Features>;
    vk13.pNext = nullptr;
    __ray_features bits{};
    if ( h.acceleration_structure || h.ray_query ) {
      const auto caps = pd.ray_query_support();
      if ( !caps.acceleration_structure || (h.ray_query && !caps.ray_query) )
        throw except::library_error("vk::device: requested acceleration structure or ray query feature unavailable");
      enable(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
      enable(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME);
      if ( h.ray_query ) enable(VK_KHR_RAY_QUERY_EXTENSION_NAME);
      bits.address.bufferDeviceAddress = bits.acceleration.accelerationStructure = 1u;
      bits.query.rayQuery = h.ray_query;
      vk13.pNext = bits.chain(h.ray_query);
      __acceleration_structure = true;
      __ray_query = h.ray_query;
    }

    VkDeviceCreateInfo ci{};
    ci.sType = structure_type_of_v<VkDeviceCreateInfo>;
    ci.queueCreateInfoCount = unique_n;
    ci.pQueueCreateInfos = queue_cis;
    ci.enabledExtensionCount = num_exts;
    ci.ppEnabledExtensionNames = num_exts ? exts : nullptr;
    ci.pEnabledFeatures = &h.required_features;
    if ( pd.api_version() >= VK_API_VERSION_1_3 )
      ci.pNext = &vk13;
    else {
      if ( vk13.robustImageAccess || vk13.inlineUniformBlock || vk13.descriptorBindingInlineUniformBlockUpdateAfterBind
           || vk13.pipelineCreationCacheControl || vk13.privateData || vk13.shaderDemoteToHelperInvocation || vk13.shaderTerminateInvocation
           || vk13.subgroupSizeControl || vk13.computeFullSubgroups || vk13.synchronization2 || vk13.textureCompressionASTC_HDR
           || vk13.shaderZeroInitializeWorkgroupMemory || vk13.dynamicRendering || vk13.shaderIntegerDotProduct || vk13.maintenance4 )
        throw except::library_error("vk::device: Vulkan 1.3 features requested on an older API");
      ci.pNext = vk13.pNext;
    }

    check_vk(vkCreateDevice(pd.handle(), &ci, host_allocation_callbacks(), &__h), "vkCreateDevice");

    ++__live_devices;
    __load_device_1_3(__h);
    if ( __acceleration_structure
         && (!vkGetBufferDeviceAddress || !vkCreateAccelerationStructureKHR || !vkDestroyAccelerationStructureKHR
             || !vkGetAccelerationStructureDeviceAddressKHR || !vkCmdBuildAccelerationStructuresKHR
             || !vkGetAccelerationStructureBuildSizesKHR || !proc_address("vkCmdBuildAccelerationStructuresKHR")
             || !proc_address("vkCreateAccelerationStructureKHR") || !proc_address("vkDestroyAccelerationStructureKHR")
             || !proc_address("vkGetAccelerationStructureDeviceAddressKHR") || !proc_address("vkGetAccelerationStructureBuildSizesKHR")
             || !proc_address("vkGetBufferDeviceAddress")) ) {
      reset();
      throw except::library_error("vk::device: missing acceleration structure command");
    }

    auto pull = [&](u32 family, queue &out) {
      if ( family == ~0u ) return;
      VkQueue q = nullptr;
      if ( vkGetDeviceQueue ) vkGetDeviceQueue(__h, family, 0, &q);
      out = queue(q, family, 0);
    };
    pull(__graphics_family, __graphics);
    pull(__compute_family, __compute);
    pull(__transfer_family, __transfer);
    pull(__present_family, __present);
  }

  device(const device &) = delete;

  device(device &&o) noexcept
      : __h(o.__h), __pd(o.__pd), __graphics(o.__graphics), __compute(o.__compute), __transfer(o.__transfer), __present(o.__present),
        __graphics_family(o.__graphics_family), __compute_family(o.__compute_family), __transfer_family(o.__transfer_family),
        __present_family(o.__present_family), __acceleration_structure(o.__acceleration_structure), __ray_query(o.__ray_query)
  {
    o.__h = nullptr;
  }

  device &operator=(const device &) = delete;

  device &
  operator=(device &&o) noexcept
  {
    if ( this != &o ) {
      reset();
      __h = o.__h;
      __pd = o.__pd;
      __graphics = o.__graphics;
      __compute = o.__compute;
      __transfer = o.__transfer;
      __present = o.__present;
      __graphics_family = o.__graphics_family;
      __compute_family = o.__compute_family;
      __transfer_family = o.__transfer_family;
      __present_family = o.__present_family;
      __acceleration_structure = o.__acceleration_structure;
      __ray_query = o.__ray_query;
      o.__h = nullptr;
    }
    return *this;
  }

  VkDevice
  handle() const noexcept
  {
    return __h;
  }

  bool
  valid() const noexcept
  {
    return __h != nullptr;
  }

  explicit
  operator bool() const noexcept
  {
    return valid();
  }

  const physical_device &
  physical() const noexcept
  {
    return __pd;
  }

  [[nodiscard]] bool
  acceleration_structure_enabled() const noexcept
  {
    return __h && __acceleration_structure;
  }

  [[nodiscard]] bool
  ray_query_enabled() const noexcept
  {
    return __h && __ray_query;
  }

  const queue &
  graphics() const noexcept
  {
    return __graphics;
  }

  const queue &
  compute() const noexcept
  {
    return __compute;
  }

  const queue &
  transfer() const noexcept
  {
    return __transfer;
  }

  const queue &
  present() const noexcept
  {
    return __present;
  }

  u32
  graphics_family() const noexcept
  {
    return __graphics_family;
  }

  u32
  compute_family() const noexcept
  {
    return __compute_family;
  }

  u32
  transfer_family() const noexcept
  {
    return __transfer_family;
  }

  u32
  present_family() const noexcept
  {
    return __present_family;
  }

  void
  wait_idle()
  {
    if ( !__h || !vkDeviceWaitIdle ) return;
    check_vk(vkDeviceWaitIdle(__h), "vkDeviceWaitIdle");
  }

  void *
  proc_address(const char *name) const noexcept
  {
    if ( !__h || !name || !vkGetDeviceProcAddr ) return nullptr;
    return reinterpret_cast<void *>(vkGetDeviceProcAddr(__h, name));
  }

  void
  reset() noexcept
  {
    if ( __h ) {

      if ( vkDeviceWaitIdle ) (void)vkDeviceWaitIdle(__h);
      if ( vkDestroyDevice ) vkDestroyDevice(__h, host_allocation_callbacks());
      --__live_devices;
    }
    __h = nullptr;
    __graphics = queue{};
    __compute = queue{};
    __transfer = queue{};
    __present = queue{};
    __graphics_family = ~0u;
    __compute_family = ~0u;
    __transfer_family = ~0u;
    __present_family = ~0u;
  }
};

};      // namespace vk
};      // namespace gfx
};      // namespace micron
