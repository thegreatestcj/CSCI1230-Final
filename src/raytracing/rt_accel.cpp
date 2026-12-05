#include "rt_accel.h"

#include <algorithm>
#include <chrono>
#include <cstring>

namespace rt {

namespace {

constexpr uint8_t kMaskOpaque = 0x01;
constexpr uint8_t kMaskTransmissive = 0x02;
constexpr VkDeviceSize kScratchBudget = 256ull << 20;

float elapsedMs(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
}

VkTransformMatrixKHR toVkTransform(const glm::mat4& m)
{
    VkTransformMatrixKHR out;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 4; ++col) {
            out.matrix[row][col] = m[col][row];
        }
    }
    return out;
}

} // namespace

void SceneAccel::init(const Context* ctx, const Dispatch* vk)
{
    _ctx = ctx;
    _vk = vk;

    VkPhysicalDeviceAccelerationStructurePropertiesKHR asProps { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR };
    VkPhysicalDeviceProperties2 props { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &asProps };
    vkGetPhysicalDeviceProperties2(ctx->physicalDevice, &props);
    _scratchAlignment = std::max<VkDeviceSize>(asProps.minAccelerationStructureScratchOffsetAlignment, 1);
}

SceneAccel::Accel SceneAccel::createAccel(VkAccelerationStructureTypeKHR type, VkDeviceSize size)
{
    Accel accel;
    accel.storage = createBuffer(*_ctx, size,
        VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, false);

    VkAccelerationStructureCreateInfoKHR info { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
    info.buffer = accel.storage.buffer;
    info.size = size;
    info.type = type;
    _vk->createAccelerationStructure(_ctx->device, &info, nullptr, &accel.handle);

    VkAccelerationStructureDeviceAddressInfoKHR addressInfo { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR };
    addressInfo.accelerationStructure = accel.handle;
    accel.address = _vk->getAccelerationStructureDeviceAddress(_ctx->device, &addressInfo);
    return accel;
}

void SceneAccel::destroyAccel(Accel& accel)
{
    if (accel.handle != VK_NULL_HANDLE) {
        _vk->destroyAccelerationStructure(_ctx->device, accel.handle, nullptr);
    }
    destroyBuffer(*_ctx, accel.storage);
    accel = {};
}

void SceneAccel::destroy()
{
    if (!_ctx) {
        return;
    }
    for (Accel& blas : _blas) {
        destroyAccel(blas);
    }
    _blas.clear();
    destroyAccel(_tlas);
    destroyBuffer(*_ctx, _tlasScratch);
    for (Buffer& buffer : _instanceBuffers) {
        destroyBuffer(*_ctx, buffer);
    }
    _instanceBuffers.clear();
    _instanceMask.clear();
    _instanceCount = 0;
}

void SceneAccel::build(const SceneDesc& scene, Stats& stats)
{
    destroy();

    stats.blasCount = 0;
    stats.uniqueTriangleCount = 0;
    stats.triangleCount = 0;
    stats.accelMemoryBytes = 0;

    auto blasStart = std::chrono::steady_clock::now();
    buildBlases(scene, stats);
    stats.blasBuildMs = elapsedMs(blasStart);

    _instanceCount = static_cast<uint32_t>(scene.instances.size());
    _instanceMask.resize(_instanceCount);
    _instanceCutout.assign(_instanceCount, 0);
    for (uint32_t i = 0; i < _instanceCount; ++i) {
        const InstanceDesc& instance = scene.instances[i];
        bool transmissive = instance.material < scene.materials.size() && scene.materials[instance.material].transmission > 0.f;
        _instanceMask[i] = transmissive ? kMaskTransmissive : kMaskOpaque;
        _instanceCutout[i] = instance.material < scene.materials.size() && scene.materials[instance.material].alphaCutoff > 0.f;
        stats.triangleCount += scene.meshes[instance.mesh].indexCount / 3;
    }
    stats.instanceCount = _instanceCount;

    auto tlasStart = std::chrono::steady_clock::now();
    createTlas(_instanceCount);
    _ctx->immediateSubmit([&](VkCommandBuffer cmd) { cmdRebuildTlas(cmd, 0, scene.instances); });
    stats.tlasBuildMs = elapsedMs(tlasStart);
    stats.accelMemoryBytes += _tlas.storage.size;
}

void SceneAccel::buildBlases(const SceneDesc& scene, Stats& stats)
{
    const uint32_t meshCount = static_cast<uint32_t>(scene.meshes.size());
    _blas.resize(meshCount);

    std::vector<VkAccelerationStructureGeometryKHR> geometries(meshCount);
    std::vector<VkAccelerationStructureBuildGeometryInfoKHR> buildInfos(meshCount);
    std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges(meshCount);
    std::vector<VkDeviceSize> scratchSizes(meshCount, 0);
    std::vector<uint32_t> pending;

    for (uint32_t i = 0; i < meshCount; ++i) {
        const MeshDesc& mesh = scene.meshes[i];
        const uint32_t triangleCount = mesh.indexCount / 3;
        if (triangleCount == 0 || mesh.vertexCount == 0) {
            continue;
        }

        VkAccelerationStructureGeometryKHR& geometry = geometries[i];
        geometry = { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
        geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
        geometry.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
        auto& triangles = geometry.geometry.triangles;
        triangles = { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR };
        triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
        triangles.vertexData.deviceAddress = mesh.vertexAddress;
        triangles.vertexStride = sizeof(Vertex);
        triangles.maxVertex = mesh.vertexCount - 1;
        triangles.indexType = VK_INDEX_TYPE_UINT32;
        triangles.indexData.deviceAddress = mesh.indexAddress;

        VkAccelerationStructureBuildGeometryInfoKHR& info = buildInfos[i];
        info = { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
        info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
        info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
        info.geometryCount = 1;
        info.pGeometries = &geometry;

        VkAccelerationStructureBuildSizesInfoKHR sizes { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
        _vk->getAccelerationStructureBuildSizes(_ctx->device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &triangleCount, &sizes);

        _blas[i] = createAccel(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, sizes.accelerationStructureSize);
        info.dstAccelerationStructure = _blas[i].handle;

        ranges[i] = {};
        ranges[i].primitiveCount = triangleCount;
        ranges[i].primitiveOffset = mesh.firstIndex * sizeof(uint32_t);
        scratchSizes[i] = alignUp(sizes.buildScratchSize, _scratchAlignment);
        pending.push_back(i);

        stats.blasCount++;
        stats.uniqueTriangleCount += triangleCount;
        stats.accelMemoryBytes += sizes.accelerationStructureSize;
    }

    // Build in batches so one scratch allocation never exceeds the budget.
    size_t begin = 0;
    while (begin < pending.size()) {
        size_t end = begin;
        VkDeviceSize total = 0;
        while (end < pending.size() && (end == begin || total + scratchSizes[pending[end]] <= kScratchBudget)) {
            total += scratchSizes[pending[end]];
            ++end;
        }

        Buffer scratch = createBuffer(*_ctx, total,
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, false, _scratchAlignment);

        std::vector<VkAccelerationStructureBuildGeometryInfoKHR> batchInfos;
        std::vector<const VkAccelerationStructureBuildRangeInfoKHR*> batchRanges;
        VkDeviceSize offset = 0;
        for (size_t k = begin; k < end; ++k) {
            uint32_t i = pending[k];
            buildInfos[i].scratchData.deviceAddress = scratch.address + offset;
            offset += scratchSizes[i];
            batchInfos.push_back(buildInfos[i]);
            batchRanges.push_back(&ranges[i]);
        }

        _ctx->immediateSubmit([&](VkCommandBuffer cmd) {
            _vk->cmdBuildAccelerationStructures(cmd, static_cast<uint32_t>(batchInfos.size()), batchInfos.data(), batchRanges.data());
        });

        destroyBuffer(*_ctx, scratch);
        begin = end;
    }
}

void SceneAccel::createTlas(uint32_t instanceCount)
{
    const VkDeviceSize instanceBytes = std::max<VkDeviceSize>(instanceCount, 1) * sizeof(VkAccelerationStructureInstanceKHR);
    _instanceBuffers.resize(_ctx->framesInFlight);
    for (Buffer& buffer : _instanceBuffers) {
        buffer = createBuffer(*_ctx, instanceBytes,
            VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, true, 16);
    }

    VkAccelerationStructureGeometryKHR geometry { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
    geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    geometry.geometry.instances = { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR };

    VkAccelerationStructureBuildGeometryInfoKHR info { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
    info.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    info.geometryCount = 1;
    info.pGeometries = &geometry;

    VkAccelerationStructureBuildSizesInfoKHR sizes { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
    _vk->getAccelerationStructureBuildSizes(_ctx->device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &instanceCount, &sizes);

    _tlas = createAccel(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, sizes.accelerationStructureSize);
    _tlasScratch = createBuffer(*_ctx, alignUp(sizes.buildScratchSize, _scratchAlignment),
        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, false, _scratchAlignment);
}

void SceneAccel::writeInstances(uint32_t frameSlot, const std::vector<InstanceDesc>& instances)
{
    auto* out = static_cast<VkAccelerationStructureInstanceKHR*>(_instanceBuffers[frameSlot].mapped);
    for (uint32_t i = 0; i < _instanceCount; ++i) {
        const InstanceDesc& instance = instances[i];
        VkAccelerationStructureInstanceKHR vkInstance {};
        vkInstance.transform = toVkTransform(instance.transform);
        vkInstance.instanceCustomIndex = i & 0xFFFFFF;
        vkInstance.mask = _instanceMask[i];
        vkInstance.instanceShaderBindingTableRecordOffset = 0;
        vkInstance.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
        if (_instanceCutout[i]) {
            vkInstance.flags |= VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR; // run the any-hit shader
        }
        vkInstance.accelerationStructureReference = _blas[instance.mesh].address;
        std::memcpy(out + i, &vkInstance, sizeof(vkInstance));
    }
}

void SceneAccel::cmdRebuildTlas(VkCommandBuffer cmd, uint32_t frameSlot, const std::vector<InstanceDesc>& instances)
{
    if (instances.size() != _instanceCount) {
        return;
    }
    frameSlot %= static_cast<uint32_t>(_instanceBuffers.size());
    writeInstances(frameSlot, instances);

    VkAccelerationStructureGeometryKHR geometry { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
    geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    geometry.geometry.instances = { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR };
    geometry.geometry.instances.data.deviceAddress = _instanceBuffers[frameSlot].address;

    VkAccelerationStructureBuildGeometryInfoKHR info { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
    info.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    info.geometryCount = 1;
    info.pGeometries = &geometry;
    info.dstAccelerationStructure = _tlas.handle;
    info.scratchData.deviceAddress = _tlasScratch.address;

    VkAccelerationStructureBuildRangeInfoKHR range {};
    range.primitiveCount = _instanceCount;
    const VkAccelerationStructureBuildRangeInfoKHR* rangePtr = &range;

    auto barrier = [&](VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess) {
        VkMemoryBarrier2 memory { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
        memory.srcStageMask = srcStage;
        memory.srcAccessMask = srcAccess;
        memory.dstStageMask = dstStage;
        memory.dstAccessMask = dstAccess;
        VkDependencyInfo dependency { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &memory;
        vkCmdPipelineBarrier2(cmd, &dependency);
    };

    barrier(VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR,
        VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
    _vk->cmdBuildAccelerationStructures(cmd, 1, &info, &rangePtr);
    barrier(VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
        VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
}

} // namespace rt
