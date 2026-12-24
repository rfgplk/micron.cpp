//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
//
// Fake Vulkan loader. Vary extension advertisements independently of feature
// bits and inspect the synchronous creation chain before it goes out of scope.

#include "../../src/gfx/vk/device.hpp"
#include "../snowball/snowball.hpp"

using namespace micron::gfx::vk;

namespace
{
constexpr const char *names[]{ VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
                               VK_KHR_RAY_QUERY_EXTENSION_NAME };
u32 available{}, requested{}, creates{}, destroys{};
bool missing_command{};
bool api12{};

static void
destroy(VkDevice, const VkAllocationCallbacks *allocator)
{
  sb::require(allocator == host_allocation_callbacks());
  ++destroys;
}

static PFN_vkVoidFunction
resolve(VkDevice, const char *name)
{
  if ( !micron::strcmp(name, "vkGetDeviceProcAddr") ) return reinterpret_cast<PFN_vkVoidFunction>(resolve);
  if ( !micron::strcmp(name, "vkDestroyDevice") ) return reinterpret_cast<PFN_vkVoidFunction>(destroy);
  if ( !micron::strcmp(name, "vkGetDeviceQueue") || !micron::strcmp(name, "vkDeviceWaitIdle") ) return nullptr;
  if ( missing_command && !micron::strcmp(name, "vkCmdBuildAccelerationStructuresKHR") ) return nullptr;
  return +[]() { sb::require(false); };
}

static VkResult
create(VkPhysicalDevice, const VkDeviceCreateInfo *ci, const VkAllocationCallbacks *allocator, VkDevice *out)
{
  sb::require(allocator == host_allocation_callbacks());
  sb::require(ci->enabledExtensionCount == requested);
  for ( u32 j = 0; j < requested; ++j ) {
    u32 count = 0;
    for ( u32 k = 0; k < requested; ++k ) count += !micron::strcmp(names[j], ci->ppEnabledExtensionNames[k]);
    sb::require(count == 1);
  }
  const void *next = ci->pNext;
  if ( !api12 ) {
    const auto *v13 = static_cast<const VkPhysicalDeviceVulkan13Features *>(next);
    sb::require(v13 && v13->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES && v13->dynamicRendering);
    next = v13->pNext;
  }
  if ( requested ) {
    const auto *address = static_cast<const VkPhysicalDeviceBufferDeviceAddressFeatures *>(next);
    sb::require(address && address->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES
                && address->bufferDeviceAddress);
    const auto *as = static_cast<const VkPhysicalDeviceAccelerationStructureFeaturesKHR *>(address->pNext);
    sb::require(as && as->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR && as->accelerationStructure);
    sb::require(!as->accelerationStructureHostCommands && !as->accelerationStructureIndirectBuild);
    const auto *query = static_cast<const VkPhysicalDeviceRayQueryFeaturesKHR *>(as->pNext);
    if ( requested == 3 )
      sb::require(query && query->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR && query->rayQuery && !query->pNext);
    else
      sb::require(!query);
  } else
    sb::require(!next);
  *out = reinterpret_cast<VkDevice>(&creates);
  ++creates;
  return VK_SUCCESS;
}
}      // namespace

int
main()
{
  vkGetDeviceProcAddr = resolve;
  vkCreateDevice = create;
  vkGetPhysicalDeviceProperties = [](VkPhysicalDevice, VkPhysicalDeviceProperties *p) { p->apiVersion = VK_API_VERSION_1_3; };
  vkGetPhysicalDeviceQueueFamilyProperties = [](VkPhysicalDevice, u32 *count, VkQueueFamilyProperties *p) {
    *count = 1;
    p->queueFlags = VK_QUEUE_COMPUTE_BIT;
  };
  vkEnumerateDeviceExtensionProperties = [](VkPhysicalDevice, const char *, u32 *count, VkExtensionProperties *props) {
    u32 n = 0;
    for ( u32 j = 0; j < 3; ++j )
      if ( available & (1u << j) ) {
        if ( props ) micron::strcpy(props[n].extensionName, names[j]);
        ++n;
      }
    *count = n;
    return VK_SUCCESS;
  };
  vkGetPhysicalDeviceFeatures2 = [](VkPhysicalDevice, VkPhysicalDeviceFeatures2 *features) {
    auto *address = static_cast<VkPhysicalDeviceBufferDeviceAddressFeatures *>(features->pNext);
    auto *as = static_cast<VkPhysicalDeviceAccelerationStructureFeaturesKHR *>(address->pNext);
    auto *query = static_cast<VkPhysicalDeviceRayQueryFeaturesKHR *>(as->pNext);
    address->bufferDeviceAddress = (available >> 3u) & 1u;
    as->accelerationStructure = (available >> 4u) & 1u;
    as->accelerationStructureHostCommands = 1;
    if ( query ) query->rayQuery = (available >> 5u) & 1u;
  };
  vkGetPhysicalDeviceProperties2 = [](VkPhysicalDevice, VkPhysicalDeviceProperties2 *properties) {
    auto *as = static_cast<VkPhysicalDeviceAccelerationStructurePropertiesKHR *>(properties->pNext);
    sb::require(as && as->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR);
    as->minAccelerationStructureScratchOffsetAlignment = 256;
  };

  sb::test_case("three extension names and three independent feature bits");
  physical_device pd(reinterpret_cast<VkPhysicalDevice>(&available));
  for ( available = 0; available < 64; ++available ) {
    const auto caps = pd.ray_query_support();
    const bool as = (available & 0x1bu) == 0x1bu;
    sb::require(caps.acceleration_structure == as && caps.ray_query == (available == 63));
    sb::require(caps.properties.minAccelerationStructureScratchOffsetAlignment == (as ? 256u : 0u));
  }
  sb::end_test_case();

  sb::test_case("optional device chain, deduplication, moves and failure cleanup");
  device_hints hints{ .graphics = false, .transfer = false, .present = false };
  hints.required_vk13_features.dynamicRendering = 1;
  available = 0;
  {
    device basic(pd, hints);
    sb::require(!basic.acceleration_structure_enabled() && !basic.ray_query_enabled());
  }
  hints.ray_query = true;
  bool refused = false;
  try {
    device unsupported(pd, hints);
  } catch ( const micron::except::library_error & ) {
    refused = true;
  }
  sb::require(refused && creates == 1 && destroys == 1);
  for ( requested = 2; requested <= 3; ++requested ) {
    available = requested == 2 ? 0x1b : 63;
    hints.acceleration_structure = requested == 2;
    hints.ray_query = requested == 3;
    hints.extra_extensions = names;
    hints.extra_extensions_count = 1;
    device original(pd, hints);
    device moved(micron::move(original));
    sb::require(!original.acceleration_structure_enabled() && !original.ray_query_enabled());
    sb::require(moved.acceleration_structure_enabled() && moved.ray_query_enabled() == hints.ray_query);
    original = micron::move(moved);
    sb::require(!moved.acceleration_structure_enabled() && original.ray_query_enabled() == hints.ray_query);
  }
  requested = 3;
  missing_command = true;
  refused = false;
  try {
    device incomplete(pd, hints);
  } catch ( const micron::except::library_error & ) {
    refused = true;
  }
  sb::require(refused && creates == 4 && destroys == creates && __live_devices == 0);
  sb::end_test_case();

  sb::test_case("application version bounds the feature chain");
  missing_command = false;
  const physical_device old(pd.handle(), VK_API_VERSION_1_1);
  sb::require(!old.ray_query_support().acceleration_structure);
  const physical_device lower(pd.handle(), VK_API_VERSION_1_2);
  api12 = true;
  refused = false;
  try {
    device invalid(lower, hints);
  } catch ( const micron::except::library_error & ) {
    refused = true;
  }
  sb::require(refused && creates == 4);
  hints.required_vk13_features = {};
  {
    device enabled(lower, hints);
    sb::require(enabled.ray_query_enabled());
  }
  sb::require(creates == 5 && destroys == creates && __live_devices == 0);
  sb::end_test_case();

  sb::test_case("deferred host operation statuses");
  constexpr VkResult states[]{ VK_THREAD_IDLE_KHR, VK_THREAD_DONE_KHR, VK_OPERATION_DEFERRED_KHR, VK_OPERATION_NOT_DEFERRED_KHR };
  for ( auto status : states ) {
    sb::require(check_vk_ok(status, "deferred") == status);
    sb::require(micron::strcmp(result_name(status), "VK_RESULT_UNKNOWN") != 0);
  }
  sb::end_test_case();
  return 1;
}
