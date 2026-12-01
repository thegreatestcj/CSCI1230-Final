#include "rt_vk.h"

#include <cstdio>
#include <cstdlib>

namespace rt {

const std::vector<const char*>& requiredDeviceExtensions()
{
    static const std::vector<const char*> extensions = {
        VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
        VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME,
        VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,
    };
    return extensions;
}

bool Dispatch::load(VkDevice device)
{
#define RT_LOAD(member, name) \
    member = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name)); \
    if (!member) { \
        std::fprintf(stderr, "[rt] missing device function %s\n", #name); \
        return false; \
    }

    RT_LOAD(createAccelerationStructure, vkCreateAccelerationStructureKHR)
    RT_LOAD(destroyAccelerationStructure, vkDestroyAccelerationStructureKHR)
    RT_LOAD(getAccelerationStructureBuildSizes, vkGetAccelerationStructureBuildSizesKHR)
    RT_LOAD(getAccelerationStructureDeviceAddress, vkGetAccelerationStructureDeviceAddressKHR)
    RT_LOAD(cmdBuildAccelerationStructures, vkCmdBuildAccelerationStructuresKHR)
    RT_LOAD(createRayTracingPipelines, vkCreateRayTracingPipelinesKHR)
    RT_LOAD(getRayTracingShaderGroupHandles, vkGetRayTracingShaderGroupHandlesKHR)
    RT_LOAD(cmdTraceRays, vkCmdTraceRaysKHR)
#undef RT_LOAD
    return true;
}

Buffer createBuffer(const Context& ctx, VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible, VkDeviceSize alignment)
{
    Buffer out;
    out.size = size;

    VkBufferCreateInfo info { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    info.size = size;
    info.usage = usage;

    VmaAllocationCreateInfo allocInfo {};
    allocInfo.usage = hostVisible ? VMA_MEMORY_USAGE_CPU_TO_GPU : VMA_MEMORY_USAGE_GPU_ONLY;
    if (hostVisible) {
        allocInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
    }

    VmaAllocationInfo result {};
    VkResult err = alignment > 0
        ? vmaCreateBufferWithAlignment(ctx.allocator, &info, &allocInfo, alignment, &out.buffer, &out.allocation, &result)
        : vmaCreateBuffer(ctx.allocator, &info, &allocInfo, &out.buffer, &out.allocation, &result);
    if (err != VK_SUCCESS) {
        std::fprintf(stderr, "[rt] buffer allocation of %llu bytes failed (%d)\n", static_cast<unsigned long long>(size), err);
        std::abort();
    }
    out.mapped = result.pMappedData;

    if (usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) {
        VkBufferDeviceAddressInfo addressInfo { .sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = out.buffer };
        out.address = vkGetBufferDeviceAddress(ctx.device, &addressInfo);
    }
    return out;
}

void destroyBuffer(const Context& ctx, Buffer& buffer)
{
    if (buffer.buffer != VK_NULL_HANDLE) {
        vmaDestroyBuffer(ctx.allocator, buffer.buffer, buffer.allocation);
    }
    buffer = {};
}

} // namespace rt
