//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../memory/cstring.hpp"
#include "../../types.hpp"

#include "errors.hpp"
#include "vulkan.hpp"

namespace micron
{
namespace gfx
{
namespace vk
{

inline constexpr u32 max_queue_families = 16;

struct ray_query_capabilities {
  bool acceleration_structure{};
  bool ray_query{};
  VkPhysicalDeviceAccelerationStructurePropertiesKHR properties{};
};

struct __ray_features {
  VkPhysicalDeviceBufferDeviceAddressFeatures address{};
  VkPhysicalDeviceAccelerationStructureFeaturesKHR acceleration{};
  VkPhysicalDeviceRayQueryFeaturesKHR query{};

  void *
  chain(bool include_query) noexcept
  {
    address.sType = structure_type_of_v<decltype(address)>;
    address.pNext = &acceleration;
    acceleration.sType = structure_type_of_v<decltype(acceleration)>;
    acceleration.pNext = include_query ? &query : nullptr;
    query.sType = structure_type_of_v<decltype(query)>;
    return &address;
  }
};

class physical_device
{
  VkPhysicalDevice __h = nullptr;
  VkPhysicalDeviceProperties __props{};
  VkPhysicalDeviceFeatures __features{};
  VkPhysicalDeviceMemoryProperties __mem_props{};
  VkQueueFamilyProperties __qf_props[max_queue_families]{};
  u32 __qf_count = 0;
  u32 __api_version{};

  void
  __refresh() noexcept
  {
    if ( !__h ) return;
    if ( vkGetPhysicalDeviceProperties ) vkGetPhysicalDeviceProperties(__h, &__props);
    if ( vkGetPhysicalDeviceFeatures ) vkGetPhysicalDeviceFeatures(__h, &__features);
    if ( vkGetPhysicalDeviceMemoryProperties ) vkGetPhysicalDeviceMemoryProperties(__h, &__mem_props);
    if ( vkGetPhysicalDeviceQueueFamilyProperties ) {
      u32 n = max_queue_families;
      vkGetPhysicalDeviceQueueFamilyProperties(__h, &n, __qf_props);
      __qf_count = n > max_queue_families ? max_queue_families : n;
    }
  }

public:
  physical_device() = default;

  explicit physical_device(VkPhysicalDevice h) noexcept : physical_device(h, VK_API_VERSION_1_3) { }

  physical_device(VkPhysicalDevice h, u32 instance_version) noexcept : __h(h)
  {
    __refresh();
    __api_version = __props.apiVersion < instance_version ? __props.apiVersion : instance_version;
  }

  [[nodiscard]] u32
  api_version() const noexcept
  {
    return __api_version;
  }

  VkPhysicalDevice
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

  const VkPhysicalDeviceProperties &
  properties() const noexcept
  {
    return __props;
  }

  const VkPhysicalDeviceFeatures &
  features() const noexcept
  {
    return __features;
  }

  const VkPhysicalDeviceMemoryProperties &
  memory_properties() const noexcept
  {
    return __mem_props;
  }

  const VkQueueFamilyProperties *
  queue_family_properties() const noexcept
  {
    return __qf_props;
  }

  u32
  queue_family_count() const noexcept
  {
    return __qf_count;
  }

  u32
  select_queue_family(VkQueueFlags required, VkSurfaceKHR surf = VK_NULL_HANDLE) const noexcept
  {
    for ( u32 i = 0; i < __qf_count; ++i ) {
      if ( (__qf_props[i].queueFlags & required) != required ) continue;
      if ( surf == VK_NULL_HANDLE ) return i;
      if ( !vkGetPhysicalDeviceSurfaceSupportKHR ) continue;
      VkBool32 ok = 0;
      if ( vkGetPhysicalDeviceSurfaceSupportKHR(__h, i, surf, &ok) != VK_SUCCESS ) continue;
      if ( ok ) return i;
    }
    return ~0u;
  }

  bool
  supports_extension(const char *name) const noexcept
  {
    if ( !__h || !name || !vkEnumerateDeviceExtensionProperties ) return false;
    u32 n = 0;
    if ( vkEnumerateDeviceExtensionProperties(__h, nullptr, &n, nullptr) != VK_SUCCESS ) return false;
    if ( n == 0 ) return false;
    constexpr u32 cap = 512;
    if ( n > cap ) n = cap;
    VkExtensionProperties props[cap]{};
    if ( vkEnumerateDeviceExtensionProperties(__h, nullptr, &n, props) != VK_SUCCESS ) return false;
    for ( u32 i = 0; i < n; ++i ) {
      if ( micron::strcmp(props[i].extensionName, name) == 0 ) return true;
    }
    return false;
  }

  [[nodiscard]] ray_query_capabilities
  ray_query_support() const noexcept
  {
    ray_query_capabilities out{};
    if ( !__h || __api_version < VK_API_VERSION_1_2 || !vkGetPhysicalDeviceFeatures2 || !vkGetPhysicalDeviceProperties2
         || !supports_extension(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME)
         || !supports_extension(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) )
      return out;

    __ray_features bits{};
    VkPhysicalDeviceFeatures2 features{};
    features.sType = structure_type_of_v<decltype(features)>;
    features.pNext = bits.chain(supports_extension(VK_KHR_RAY_QUERY_EXTENSION_NAME));
    vkGetPhysicalDeviceFeatures2(__h, &features);
    if ( !bits.address.bufferDeviceAddress || !bits.acceleration.accelerationStructure ) return out;
    out.acceleration_structure = true;
    out.ray_query = bits.query.rayQuery != 0;

    VkPhysicalDeviceProperties2 properties{};
    properties.sType = structure_type_of_v<decltype(properties)>;
    out.properties.sType = structure_type_of_v<decltype(out.properties)>;
    properties.pNext = &out.properties;
    vkGetPhysicalDeviceProperties2(__h, &properties);
    return out;
  }

  bool
  is_discrete() const noexcept
  {
    return __props.deviceType == static_cast<VkPhysicalDeviceType>(VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU);
  }
};

};      // namespace vk
};      // namespace gfx
};      // namespace micron
