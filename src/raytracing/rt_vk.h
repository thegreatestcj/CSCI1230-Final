#pragma once

#include "rt_types.h"

namespace rt {

// Device extensions the host must enable for this module to work.
const std::vector<const char*>& requiredDeviceExtensions();

// KHR ray tracing entry points. The Vulkan loader does not export them, so they
// are fetched from the device at run time.
struct Dispatch {
    PFN_vkCreateAccelerationStructureKHR createAccelerationStructure = nullptr;
    PFN_vkDestroyAccelerationStructureKHR destroyAccelerationStructure = nullptr;
    PFN_vkGetAccelerationStructureBuildSizesKHR getAccelerationStructureBuildSizes = nullptr;
    PFN_vkGetAccelerationStructureDeviceAddressKHR getAccelerationStructureDeviceAddress = nullptr;
    PFN_vkCmdBuildAccelerationStructuresKHR cmdBuildAccelerationStructures = nullptr;
    PFN_vkCreateRayTracingPipelinesKHR createRayTracingPipelines = nullptr;
    PFN_vkGetRayTracingShaderGroupHandlesKHR getRayTracingShaderGroupHandles = nullptr;
    PFN_vkCmdTraceRaysKHR cmdTraceRays = nullptr;

    bool load(VkDevice device);
};

struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    void* mapped = nullptr;
    VkDeviceAddress address = 0;
    VkDeviceSize size = 0;
};

Buffer createBuffer(const Context& ctx, VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible, VkDeviceSize alignment = 0);
void destroyBuffer(const Context& ctx, Buffer& buffer);

inline VkDeviceSize alignUp(VkDeviceSize value, VkDeviceSize alignment)
{
    return (value + alignment - 1) & ~(alignment - 1);
}

} // namespace rt
