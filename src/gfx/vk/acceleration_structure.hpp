//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
// Owns the Vulkan object. Its bound storage range belongs to the caller.

#include "buffer.hpp"
#include "pointers.hpp"

namespace micron::gfx::vk
{
class acceleration_structure
{
  unique<VkAccelerationStructureKHR, acceleration_structure_k_h_r_deleter> __object{};
  bool __addressable{};

public:
  acceleration_structure() = default;

  acceleration_structure(device &dev, const buffer &storage, VkAccelerationStructureTypeKHR type, VkDeviceSize size,
                         VkDeviceSize offset = 0)
  {
    if ( !dev.acceleration_structure_enabled() || !vkCreateAccelerationStructureKHR || !vkDestroyAccelerationStructureKHR )
      throw except::library_error("vk::acceleration_structure: feature unavailable");
    if ( storage.__dev != dev.handle() || !storage || !has(storage.usage(), buffer_usage::acceleration_structure_storage) || (offset & 255u)
         || !size || offset > storage.size() || size > storage.size() - offset )
      throw except::logic_error("vk::acceleration_structure: invalid storage range");

    VkAccelerationStructureCreateInfoKHR ci{};
    ci.sType = structure_type_of_v<decltype(ci)>;
    ci.buffer = storage.handle();
    ci.offset = offset;
    ci.size = size;
    ci.type = type;
    VkAccelerationStructureKHR h{};
    check_vk(vkCreateAccelerationStructureKHR(dev.handle(), &ci, host_allocation_callbacks(), &h), "vkCreateAccelerationStructureKHR");
    __object.get_deleter().parent = dev.handle();
    __object.reset(h);
    __addressable = has(storage.usage(), buffer_usage::shader_device_address);
  }

  [[nodiscard]] static VkAccelerationStructureBuildSizesInfoKHR
  build_sizes(const device &dev, const VkAccelerationStructureBuildGeometryInfoKHR &info, const u32 *max_primitives)
  {
    if ( !dev.acceleration_structure_enabled() || !vkGetAccelerationStructureBuildSizesKHR )
      throw except::library_error("vk::acceleration_structure::build_sizes: feature unavailable");
    if ( info.geometryCount && !max_primitives ) throw except::logic_error("vk::acceleration_structure::build_sizes: missing counts");
    VkAccelerationStructureBuildSizesInfoKHR sizes{};
    sizes.sType = structure_type_of_v<decltype(sizes)>;
    vkGetAccelerationStructureBuildSizesKHR(dev.handle(), VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, max_primitives, &sizes);
    return sizes;
  }

  [[nodiscard]] VkAccelerationStructureKHR
  handle() const noexcept
  {
    return __object.get();
  }

  [[nodiscard]] bool
  valid() const noexcept
  {
    return __object.active();
  }

  explicit
  operator bool() const noexcept
  {
    return valid();
  }

  [[nodiscard]] VkDeviceAddress
  device_address() const noexcept
  {
    if ( !__addressable || !valid() || !vkGetAccelerationStructureDeviceAddressKHR ) return 0;
    VkAccelerationStructureDeviceAddressInfoKHR info{};
    info.sType = structure_type_of_v<decltype(info)>;
    info.accelerationStructure = handle();
    return vkGetAccelerationStructureDeviceAddressKHR(__object.get_deleter().parent, &info);
  }

  void
  reset() noexcept
  {
    __object.reset();
  }
};
}      // namespace micron::gfx::vk
