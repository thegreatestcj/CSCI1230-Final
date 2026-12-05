#include "rt_raytracer.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace rt {

namespace {

constexpr uint32_t kQueriesPerFrame = 3; // frame start, after TLAS rebuild, after trace

// Mirrors of the GLSL blocks in shaders/rt/rt_common.glsl.
struct GpuFrame {
    glm::mat4 viewInverse;
    glm::vec4 camera; // tanHalfFovY, aspect, aperture, focusDistance
    glm::vec4 sky; // rgb, intensity
    glm::vec4 ambient; // rgb, aoRadius
    glm::vec4 misc; // exposure, lightRadiusScale
    uint32_t frameIndex;
    uint32_t accumulatedFrames;
    uint32_t lightCount;
    uint32_t maxBounces;
    uint32_t samplesPerPixel;
    uint32_t shadowSamples;
    uint32_t aoSamples;
    uint32_t flags;
    int32_t debugView;
    int32_t pad[3];
};

struct GpuMaterial {
    glm::vec4 baseColor;
    glm::vec3 emissive;
    float metallic;
    float roughness;
    float transmission;
    float ior;
    int32_t colorTexture;
    float alphaCutoff;
    float pad[3];
};
static_assert(sizeof(GpuMaterial) == 64);

struct GpuInstance {
    uint64_t vertexAddress;
    uint64_t indexAddress;
    uint32_t firstIndex;
    uint32_t material;
    uint32_t pad[2];
};
static_assert(sizeof(GpuInstance) == 32);

struct GpuLight {
    glm::vec3 position;
    uint32_t type;
    glm::vec3 direction;
    float radius;
    glm::vec3 radiance;
    float cosOuter;
    float cosInner;
    float pad[3];
};
static_assert(sizeof(GpuLight) == 64);

enum FrameFlags : uint32_t {
    kFlagAntialias = 1 << 0,
    kFlagShadows = 1 << 1,
    kFlagSoftShadows = 1 << 2,
    kFlagReflections = 1 << 3,
    kFlagRefraction = 1 << 4,
    kFlagGlobalIllumination = 1 << 5,
    kFlagTonemap = 1 << 6,
    kFlagCutouts = 1 << 7,
};

enum Binding : uint32_t {
    kBindTlas = 0,
    kBindAccum,
    kBindOutput,
    kBindFrame,
    kBindInstances,
    kBindMaterials,
    kBindLights,
    kBindTextures,
    kBindingCount
};

VkShaderModule loadShader(VkDevice device, const std::string& path)
{
    std::ifstream file(path, std::ios::ate | std::ios::binary);
    if (!file.is_open()) {
        std::fprintf(stderr, "[rt] cannot open shader %s\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    const size_t size = static_cast<size_t>(file.tellg());
    std::vector<uint32_t> code(size / sizeof(uint32_t));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(code.data()), size);

    VkShaderModuleCreateInfo info { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    info.codeSize = code.size() * sizeof(uint32_t);
    info.pCode = code.data();
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return module;
}

} // namespace

bool RayTracer::init(const Context& ctx, const std::string& shaderDir)
{
    _ctx = ctx;
    if (!_vk.load(ctx.device)) {
        return false;
    }
    _accel.init(&_ctx, &_vk);

    if (!createPipeline(shaderDir)) {
        return false;
    }
    createShaderBindingTable();

    _frameBuffers.resize(_ctx.framesInFlight);
    _lightBuffers.resize(_ctx.framesInFlight);
    for (uint32_t i = 0; i < _ctx.framesInFlight; ++i) {
        _frameBuffers[i] = createBuffer(_ctx, sizeof(GpuFrame), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true);
        _lightBuffers[i] = createBuffer(_ctx, sizeof(GpuLight) * kMaxLights, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true);
    }

    VkQueryPoolCreateInfo queryInfo { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
    queryInfo.queryType = VK_QUERY_TYPE_TIMESTAMP;
    queryInfo.queryCount = _ctx.framesInFlight * kQueriesPerFrame;
    vkCreateQueryPool(_ctx.device, &queryInfo, nullptr, &_queryPool);
    _queryWritten.assign(_ctx.framesInFlight, false);

    VkPhysicalDeviceProperties properties {};
    vkGetPhysicalDeviceProperties(_ctx.physicalDevice, &properties);
    _timestampPeriodNs = properties.limits.timestampPeriod;
    return true;
}

void RayTracer::cleanup()
{
    if (_ctx.device == VK_NULL_HANDLE) {
        return;
    }
    _accel.destroy();
    destroyAccumulationImage();
    for (Buffer& buffer : _frameBuffers) {
        destroyBuffer(_ctx, buffer);
    }
    for (Buffer& buffer : _lightBuffers) {
        destroyBuffer(_ctx, buffer);
    }
    destroyBuffer(_ctx, _instanceData);
    destroyBuffer(_ctx, _materialData);
    destroyBuffer(_ctx, _sbt);

    if (_queryPool) vkDestroyQueryPool(_ctx.device, _queryPool, nullptr);
    if (_descriptorPool) vkDestroyDescriptorPool(_ctx.device, _descriptorPool, nullptr);
    if (_pipeline) vkDestroyPipeline(_ctx.device, _pipeline, nullptr);
    if (_pipelineLayout) vkDestroyPipelineLayout(_ctx.device, _pipelineLayout, nullptr);
    if (_setLayout) vkDestroyDescriptorSetLayout(_ctx.device, _setLayout, nullptr);
    _queryPool = VK_NULL_HANDLE;
    _descriptorPool = VK_NULL_HANDLE;
    _pipeline = VK_NULL_HANDLE;
    _pipelineLayout = VK_NULL_HANDLE;
    _setLayout = VK_NULL_HANDLE;
    _sceneReady = false;
}

bool RayTracer::createPipeline(const std::string& shaderDir)
{
    const VkShaderStageFlags rgen = VK_SHADER_STAGE_RAYGEN_BIT_KHR;
    const VkShaderStageFlags chit = VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR;
    const VkShaderStageFlags hit = chit | VK_SHADER_STAGE_ANY_HIT_BIT_KHR;
    const VkShaderStageFlags miss = VK_SHADER_STAGE_MISS_BIT_KHR;

    std::array<VkDescriptorSetLayoutBinding, kBindingCount> bindings {};
    bindings[kBindTlas] = { kBindTlas, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, rgen };
    bindings[kBindAccum] = { kBindAccum, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, rgen };
    bindings[kBindOutput] = { kBindOutput, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, rgen };
    bindings[kBindFrame] = { kBindFrame, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, rgen | hit | miss };
    bindings[kBindInstances] = { kBindInstances, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, hit };
    bindings[kBindMaterials] = { kBindMaterials, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, hit };
    bindings[kBindLights] = { kBindLights, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, rgen };
    bindings[kBindTextures] = { kBindTextures, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaxTextures, hit };

    std::array<VkDescriptorBindingFlags, kBindingCount> bindingFlags {};
    bindingFlags[kBindTextures] = VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT | VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;

    VkDescriptorSetLayoutBindingFlagsCreateInfo flagsInfo { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO };
    flagsInfo.bindingCount = kBindingCount;
    flagsInfo.pBindingFlags = bindingFlags.data();

    VkDescriptorSetLayoutCreateInfo layoutInfo { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .pNext = &flagsInfo };
    layoutInfo.bindingCount = kBindingCount;
    layoutInfo.pBindings = bindings.data();
    if (vkCreateDescriptorSetLayout(_ctx.device, &layoutInfo, nullptr, &_setLayout) != VK_SUCCESS) {
        return false;
    }

    VkPipelineLayoutCreateInfo pipelineLayoutInfo { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    pipelineLayoutInfo.setLayoutCount = 1;
    pipelineLayoutInfo.pSetLayouts = &_setLayout;
    if (vkCreatePipelineLayout(_ctx.device, &pipelineLayoutInfo, nullptr, &_pipelineLayout) != VK_SUCCESS) {
        return false;
    }

    // Stage order defines the shader group order used by the binding table.
    struct StageSource {
        const char* file;
        VkShaderStageFlagBits stage;
    };
    const std::array<StageSource, 5> sources { {
        { "raytrace.rgen.spv", VK_SHADER_STAGE_RAYGEN_BIT_KHR },
        { "raytrace.rmiss.spv", VK_SHADER_STAGE_MISS_BIT_KHR },
        { "shadow.rmiss.spv", VK_SHADER_STAGE_MISS_BIT_KHR },
        { "raytrace.rchit.spv", VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR },
        { "raytrace.rahit.spv", VK_SHADER_STAGE_ANY_HIT_BIT_KHR },
    } };

    std::array<VkPipelineShaderStageCreateInfo, 5> stages {};
    bool loaded = true;
    for (size_t i = 0; i < sources.size(); ++i) {
        stages[i] = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };
        stages[i].stage = sources[i].stage;
        stages[i].module = loadShader(_ctx.device, shaderDir + sources[i].file);
        stages[i].pName = "main";
        loaded = loaded && stages[i].module != VK_NULL_HANDLE;
    }

    std::array<VkRayTracingShaderGroupCreateInfoKHR, 4> groups {};
    for (uint32_t i = 0; i < groups.size(); ++i) {
        groups[i] = { .sType = VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR };
        groups[i].type = VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR;
        groups[i].generalShader = i;
        groups[i].closestHitShader = VK_SHADER_UNUSED_KHR;
        groups[i].anyHitShader = VK_SHADER_UNUSED_KHR;
        groups[i].intersectionShader = VK_SHADER_UNUSED_KHR;
    }
    groups[3].type = VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR;
    groups[3].generalShader = VK_SHADER_UNUSED_KHR;
    groups[3].closestHitShader = 3;
    groups[3].anyHitShader = 4; // only reached by instances flagged as not opaque

    VkResult result = VK_ERROR_INITIALIZATION_FAILED;
    if (loaded) {
        VkRayTracingPipelineCreateInfoKHR pipelineInfo { .sType = VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR };
        pipelineInfo.stageCount = static_cast<uint32_t>(stages.size());
        pipelineInfo.pStages = stages.data();
        pipelineInfo.groupCount = static_cast<uint32_t>(groups.size());
        pipelineInfo.pGroups = groups.data();
        pipelineInfo.maxPipelineRayRecursionDepth = 1; // every ray is traced from the raygen shader
        pipelineInfo.layout = _pipelineLayout;
        result = _vk.createRayTracingPipelines(_ctx.device, VK_NULL_HANDLE, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &_pipeline);
    }

    for (auto& stage : stages) {
        if (stage.module != VK_NULL_HANDLE) {
            vkDestroyShaderModule(_ctx.device, stage.module, nullptr);
        }
    }
    return result == VK_SUCCESS;
}

void RayTracer::createShaderBindingTable()
{
    VkPhysicalDeviceRayTracingPipelinePropertiesKHR rtProps { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR };
    VkPhysicalDeviceProperties2 props { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &rtProps };
    vkGetPhysicalDeviceProperties2(_ctx.physicalDevice, &props);

    const uint32_t groupCount = 4;
    const VkDeviceSize handleSize = rtProps.shaderGroupHandleSize;
    const VkDeviceSize stride = alignUp(handleSize, rtProps.shaderGroupHandleAlignment);
    const VkDeviceSize baseAlignment = rtProps.shaderGroupBaseAlignment;

    const VkDeviceSize raygenSize = alignUp(stride, baseAlignment);
    const VkDeviceSize missSize = alignUp(2 * stride, baseAlignment);
    const VkDeviceSize hitSize = alignUp(stride, baseAlignment);

    std::vector<uint8_t> handles(groupCount * handleSize);
    _vk.getRayTracingShaderGroupHandles(_ctx.device, _pipeline, 0, groupCount, handles.size(), handles.data());

    _sbt = createBuffer(_ctx, raygenSize + missSize + hitSize,
        VK_BUFFER_USAGE_SHADER_BINDING_TABLE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, true, baseAlignment);

    auto* dst = static_cast<uint8_t*>(_sbt.mapped);
    std::memset(dst, 0, _sbt.size);
    std::memcpy(dst, handles.data() + 0 * handleSize, handleSize);
    std::memcpy(dst + raygenSize, handles.data() + 1 * handleSize, handleSize);
    std::memcpy(dst + raygenSize + stride, handles.data() + 2 * handleSize, handleSize);
    std::memcpy(dst + raygenSize + missSize, handles.data() + 3 * handleSize, handleSize);

    _raygenRegion = { _sbt.address, raygenSize, raygenSize };
    _missRegion = { _sbt.address + raygenSize, stride, missSize };
    _hitRegion = { _sbt.address + raygenSize + missSize, stride, hitSize };
    _callableRegion = {};
}

void RayTracer::createAccumulationImage(VkExtent2D extent)
{
    destroyAccumulationImage();
    _extent = extent;

    VkImageCreateInfo imageInfo { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = VK_FORMAT_R32G32B32A32_SFLOAT;
    imageInfo.extent = { extent.width, extent.height, 1 };
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_STORAGE_BIT;

    VmaAllocationCreateInfo allocInfo {};
    allocInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
    vmaCreateImage(_ctx.allocator, &imageInfo, &allocInfo, &_accumImage, &_accumAllocation, nullptr);

    VkImageViewCreateInfo viewInfo { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    viewInfo.image = _accumImage;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = imageInfo.format;
    viewInfo.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    vkCreateImageView(_ctx.device, &viewInfo, nullptr, &_accumView);

    _ctx.immediateSubmit([&](VkCommandBuffer cmd) {
        VkImageMemoryBarrier2 barrier { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR;
        barrier.dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = _accumImage;
        barrier.subresourceRange = viewInfo.subresourceRange;
        VkDependencyInfo dependency { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(cmd, &dependency);
    });
}

void RayTracer::destroyAccumulationImage()
{
    if (_accumView) vkDestroyImageView(_ctx.device, _accumView, nullptr);
    if (_accumImage) vmaDestroyImage(_ctx.allocator, _accumImage, _accumAllocation);
    _accumView = VK_NULL_HANDLE;
    _accumImage = VK_NULL_HANDLE;
    _accumAllocation = VK_NULL_HANDLE;
}

void RayTracer::rebuildDescriptors()
{
    if (_descriptorPool) {
        vkDestroyDescriptorPool(_ctx.device, _descriptorPool, nullptr);
    }

    const uint32_t slots = _ctx.framesInFlight;
    const uint32_t textureCount = std::max<uint32_t>(1, static_cast<uint32_t>(_textures.size()));

    const std::array<VkDescriptorPoolSize, 5> poolSizes { {
        { VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, slots },
        { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 2 * slots },
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, slots },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3 * slots },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, textureCount * slots },
    } };
    VkDescriptorPoolCreateInfo poolInfo { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    poolInfo.maxSets = slots;
    poolInfo.poolSizeCount = static_cast<uint32_t>(poolSizes.size());
    poolInfo.pPoolSizes = poolSizes.data();
    vkCreateDescriptorPool(_ctx.device, &poolInfo, nullptr, &_descriptorPool);

    _sets.assign(slots, VK_NULL_HANDLE);
    for (uint32_t slot = 0; slot < slots; ++slot) {
        VkDescriptorSetVariableDescriptorCountAllocateInfo countInfo { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO };
        countInfo.descriptorSetCount = 1;
        countInfo.pDescriptorCounts = &textureCount;

        VkDescriptorSetAllocateInfo allocInfo { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .pNext = &countInfo };
        allocInfo.descriptorPool = _descriptorPool;
        allocInfo.descriptorSetCount = 1;
        allocInfo.pSetLayouts = &_setLayout;
        vkAllocateDescriptorSets(_ctx.device, &allocInfo, &_sets[slot]);

        std::vector<VkWriteDescriptorSet> writes;
        auto addWrite = [&](uint32_t binding, VkDescriptorType type, uint32_t count) -> VkWriteDescriptorSet& {
            VkWriteDescriptorSet write { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
            write.dstSet = _sets[slot];
            write.dstBinding = binding;
            write.descriptorCount = count;
            write.descriptorType = type;
            writes.push_back(write);
            return writes.back();
        };
        writes.reserve(kBindingCount);

        VkAccelerationStructureKHR tlas = _accel.tlas();
        VkWriteDescriptorSetAccelerationStructureKHR tlasInfo { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR };
        tlasInfo.accelerationStructureCount = 1;
        tlasInfo.pAccelerationStructures = &tlas;
        if (tlas != VK_NULL_HANDLE) {
            addWrite(kBindTlas, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1).pNext = &tlasInfo;
        }

        VkDescriptorImageInfo accumInfo { VK_NULL_HANDLE, _accumView, VK_IMAGE_LAYOUT_GENERAL };
        VkDescriptorImageInfo outputInfo { VK_NULL_HANDLE, _targetView, VK_IMAGE_LAYOUT_GENERAL };
        if (_accumView != VK_NULL_HANDLE && _targetView != VK_NULL_HANDLE) {
            addWrite(kBindAccum, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1).pImageInfo = &accumInfo;
            addWrite(kBindOutput, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1).pImageInfo = &outputInfo;
        }

        VkDescriptorBufferInfo frameInfo { _frameBuffers[slot].buffer, 0, VK_WHOLE_SIZE };
        VkDescriptorBufferInfo lightInfo { _lightBuffers[slot].buffer, 0, VK_WHOLE_SIZE };
        addWrite(kBindFrame, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1).pBufferInfo = &frameInfo;
        addWrite(kBindLights, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1).pBufferInfo = &lightInfo;

        VkDescriptorBufferInfo instanceInfo { _instanceData.buffer, 0, VK_WHOLE_SIZE };
        VkDescriptorBufferInfo materialInfo { _materialData.buffer, 0, VK_WHOLE_SIZE };
        if (_instanceData.buffer != VK_NULL_HANDLE && _materialData.buffer != VK_NULL_HANDLE) {
            addWrite(kBindInstances, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1).pBufferInfo = &instanceInfo;
            addWrite(kBindMaterials, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1).pBufferInfo = &materialInfo;
        }

        if (!_textures.empty()) {
            addWrite(kBindTextures, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, static_cast<uint32_t>(_textures.size())).pImageInfo = _textures.data();
        }

        vkUpdateDescriptorSets(_ctx.device, static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);
    }
}

void RayTracer::setScene(const SceneDesc& scene)
{
    _sceneReady = false;
    _accel.build(scene, _stats);

    destroyBuffer(_ctx, _instanceData);
    destroyBuffer(_ctx, _materialData);

    _textures = scene.textures;
    if (_textures.size() > kMaxTextures) {
        _textures.resize(kMaxTextures);
    }

    const size_t instanceCount = scene.instances.size();
    _instanceData = createBuffer(_ctx, std::max<size_t>(instanceCount, 1) * sizeof(GpuInstance), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true);
    auto* gpuInstances = static_cast<GpuInstance*>(_instanceData.mapped);
    for (size_t i = 0; i < instanceCount; ++i) {
        const InstanceDesc& instance = scene.instances[i];
        const MeshDesc& mesh = scene.meshes[instance.mesh];
        gpuInstances[i] = { mesh.vertexAddress, mesh.indexAddress, mesh.firstIndex, instance.material, { 0, 0 } };
    }

    const size_t materialCount = scene.materials.size();
    _materialData = createBuffer(_ctx, std::max<size_t>(materialCount, 1) * sizeof(GpuMaterial), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true);
    auto* gpuMaterials = static_cast<GpuMaterial*>(_materialData.mapped);
    for (size_t i = 0; i < materialCount; ++i) {
        const MaterialDesc& material = scene.materials[i];
        GpuMaterial gpu {};
        gpu.baseColor = material.baseColor;
        gpu.emissive = material.emissive;
        gpu.metallic = material.metallic;
        gpu.roughness = material.roughness;
        gpu.transmission = material.transmission;
        gpu.ior = material.ior;
        gpu.colorTexture = material.colorTexture < static_cast<int32_t>(_textures.size()) ? material.colorTexture : -1;
        gpu.alphaCutoff = material.alphaCutoff;
        gpuMaterials[i] = gpu;
    }

    _instances = scene.instances;
    _instancesDirty = false;
    rebuildDescriptors();
    _sceneReady = true;
    _resetRequested = true;
}

void RayTracer::updateInstances(const std::vector<InstanceDesc>& instances)
{
    if (instances.size() != _instances.size()) {
        return;
    }
    _instances = instances;
    _instancesDirty = true;
}

void RayTracer::setLights(const std::vector<LightDesc>& lights)
{
    if (lights != _lights) {
        _lights = lights;
        if (_lights.size() > kMaxLights) {
            _lights.resize(kMaxLights);
        }
        _resetRequested = true;
    }
}

void RayTracer::readTimestamps(uint32_t slot)
{
    if (!_queryWritten[slot]) {
        return;
    }
    uint64_t ticks[kQueriesPerFrame] = {};
    VkResult result = vkGetQueryPoolResults(_ctx.device, _queryPool, slot * kQueriesPerFrame, kQueriesPerFrame, sizeof(ticks), ticks,
        sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
    if (result == VK_SUCCESS && ticks[2] >= ticks[1] && ticks[1] >= ticks[0]) {
        const double msPerTick = _timestampPeriodNs * 1e-6;
        _stats.gpuTlasRebuildMs = static_cast<float>(static_cast<double>(ticks[1] - ticks[0]) * msPerTick);
        _stats.gpuTraceMs = static_cast<float>(static_cast<double>(ticks[2] - ticks[1]) * msPerTick);
    }
}

VkAccelerationStructureKHR RayTracer::prepareAccel(VkCommandBuffer cmd)
{
    if (!_sceneReady) {
        return VK_NULL_HANDLE;
    }
    if (_instancesDirty) {
        _accel.cmdRebuildTlas(cmd, _frameCounter++ % _ctx.framesInFlight, _instances);
        _instancesDirty = false;
        _resetRequested = true;
    }
    return _accel.tlas();
}

void RayTracer::render(VkCommandBuffer cmd, VkImageView targetView, VkExtent2D extent, const CameraDesc& camera)
{
    if (!_sceneReady) {
        return;
    }
    const uint32_t slot = _frameCounter % _ctx.framesInFlight;

    if (targetView != _targetView || extent.width != _extent.width || extent.height != _extent.height) {
        vkDeviceWaitIdle(_ctx.device);
        createAccumulationImage(extent);
        _targetView = targetView;
        rebuildDescriptors();
        _resetRequested = true;
    }

    readTimestamps(slot);

    const bool restart = !settings.accumulate || _resetRequested || _instancesDirty
        || !(camera == _lastCamera) || !(settings == _lastSettings);
    if (restart) {
        _accumulatedFrames = 0;
    }
    _resetRequested = false;
    _lastCamera = camera;
    _lastSettings = settings;

    GpuFrame frame {};
    frame.viewInverse = camera.viewInverse;
    frame.camera = { camera.tanHalfFovY, camera.aspect, settings.aperture, settings.focusDistance };
    frame.sky = { settings.skyColor, settings.skyIntensity };
    frame.ambient = { settings.ambient, settings.aoRadius };
    frame.misc = { settings.exposure, settings.lightRadiusScale, 0.f, 0.f };
    frame.frameIndex = settings.accumulate ? _accumulatedFrames : _frameCounter;
    frame.accumulatedFrames = _accumulatedFrames;
    frame.lightCount = static_cast<uint32_t>(_lights.size());
    frame.maxBounces = static_cast<uint32_t>(std::clamp(settings.maxBounces, 0, 32));
    frame.samplesPerPixel = static_cast<uint32_t>(std::clamp(settings.samplesPerPixel, 1, 64));
    frame.shadowSamples = static_cast<uint32_t>(std::clamp(settings.shadowSamples, 1, 64));
    frame.aoSamples = static_cast<uint32_t>(std::clamp(settings.aoSamples, 0, 64));
    frame.flags = (settings.antialias ? kFlagAntialias : 0)
        | (settings.shadows ? kFlagShadows : 0)
        | (settings.softShadows ? kFlagSoftShadows : 0)
        | (settings.reflections ? kFlagReflections : 0)
        | (settings.refraction ? kFlagRefraction : 0)
        | (settings.globalIllumination ? kFlagGlobalIllumination : 0)
        | (settings.tonemap ? kFlagTonemap : 0)
        | (settings.cutouts ? kFlagCutouts : 0);
    frame.debugView = settings.debugView;
    std::memcpy(_frameBuffers[slot].mapped, &frame, sizeof(frame));

    auto* gpuLights = static_cast<GpuLight*>(_lightBuffers[slot].mapped);
    for (size_t i = 0; i < _lights.size(); ++i) {
        const LightDesc& light = _lights[i];
        GpuLight gpu {};
        gpu.position = light.position;
        gpu.type = static_cast<uint32_t>(light.type);
        gpu.direction = glm::normalize(light.direction);
        gpu.radius = light.radius;
        gpu.radiance = light.color * light.intensity;
        gpu.cosOuter = std::cos(light.outerAngle);
        gpu.cosInner = std::cos(std::min(light.innerAngle, light.outerAngle));
        gpuLights[i] = gpu;
    }

    const uint32_t firstQuery = slot * kQueriesPerFrame;
    vkCmdResetQueryPool(cmd, _queryPool, firstQuery, kQueriesPerFrame);
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, _queryPool, firstQuery);

    if (_instancesDirty) {
        _accel.cmdRebuildTlas(cmd, slot, _instances);
        _instancesDirty = false;
    }
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, _queryPool, firstQuery + 1);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, _pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, _pipelineLayout, 0, 1, &_sets[slot], 0, nullptr);
    _vk.cmdTraceRays(cmd, &_raygenRegion, &_missRegion, &_hitRegion, &_callableRegion, extent.width, extent.height, 1);

    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, _queryPool, firstQuery + 2);
    _queryWritten[slot] = true;

    _accumulatedFrames++;
    _frameCounter++;
    _stats.accumulatedFrames = _accumulatedFrames;
}

} // namespace rt
