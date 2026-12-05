#include "deferred_render_path.h"

#include "rt_render_path.h"
#include "scenes/scene.h"
#include "vk_descriptors.h"
#include "vk_engine.h"
#include "vk_initializers.h"
#include "vk_pipelines.h"

#include "imgui.h"

#include <fmt/format.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <span>

static_assert(FRAME_OVERLAP == 2);

namespace {

constexpr int kMaxLights = 128;
constexpr VkFormat kColorFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat kDepthFormat = VK_FORMAT_D32_SFLOAT;
constexpr VkShaderStageFlags kSceneStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

// std140 mirrors of Light and Frame in shaders/deferred/deferred_common.glsl.
struct GpuLight {
    int32_t type;
    float pad0[3];
    glm::vec3 color;
    float pad1;
    glm::vec3 position;
    float pad2;
    glm::vec3 direction;
    float pad3;
    glm::vec3 attenuation;
    float angle;
    float penumbra;
    float pad4[3];
};
static_assert(sizeof(GpuLight) == 96);

struct GpuFrame {
    glm::mat4 viewproj;
    glm::vec3 cameraPos;
    float ka;
    float kd;
    float ks;
    int32_t lightCount;
    float pad;
    GpuLight lights[kMaxLights];
};
static_assert(offsetof(GpuFrame, lights) == 96);

// Push constants of the scene passes, see deferred_object.glsl.
struct ObjectConstants {
    glm::mat4 model;
    VkDeviceAddress vertexBuffer;
    int32_t textureIndex;
    float blend;
    glm::vec4 ambient;
    glm::vec4 diffuse;
    glm::vec4 specular;
};
static_assert(sizeof(ObjectConstants) == 128);

// The engine's lights are physical (radiance, inverse-square falloff); the
// renderer takes a colour and an attenuation function.
GpuLight toLight(const SceneLight& light, float scale)
{
    GpuLight out {};
    switch (light.type) {
    case SceneLight::Type::Point: out.type = 0; break;
    case SceneLight::Type::Directional: out.type = 1; break;
    case SceneLight::Type::Spot: out.type = 2; break;
    }
    glm::vec3 dir = light.direction;
    if (glm::dot(dir, dir) > 1e-12f) dir = glm::normalize(dir);

    out.color = light.color * light.intensity * scale;
    out.position = light.position;
    out.direction = dir;
    out.attenuation = glm::vec3(0.f, 0.f, 1.f);
    out.angle = light.outerAngle;
    out.penumbra = light.outerAngle - light.innerAngle;
    return out;
}

// glTF metallic-roughness material -> the Phong material the renderer shades.
ObjectConstants toObject(const RenderObject& r)
{
    MaterialParams p;
    if (r.sourceMaterial) {
        p = r.sourceMaterial->params;
    }
    const glm::vec3 base(p.baseColor);
    const float roughness = std::clamp(p.roughness, 0.05f, 1.f);
    const float alpha = roughness * roughness;
    const glm::vec3 specular = glm::mix(glm::vec3(1.f), base, p.metallic) * (1.f - roughness);
    const float shininess = std::clamp(2.f / (alpha * alpha) - 2.f, 1.f, 512.f);

    ObjectConstants out {};
    out.model = r.transform;
    out.vertexBuffer = r.vertexBufferAddress;
    out.textureIndex = p.hasColorTexture ? static_cast<int32_t>(p.colorTexID) : -1;
    out.blend = 1.f;
    out.ambient = glm::vec4(base, 1.f);
    out.diffuse = glm::vec4(base, 1.f);
    out.specular = glm::vec4(specular, shininess);
    return out;
}

void transition(VkCommandBuffer cmd, const AllocatedImage& image, VkImageLayout from, VkImageLayout to)
{
    VkImageMemoryBarrier2 barrier { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_MEMORY_READ_BIT;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.subresourceRange = vkinit::image_subresource_range(
        image.imageFormat == kDepthFormat ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT);
    barrier.image = image.image;

    VkDependencyInfo dependency { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dependency);
}

// The shared PipelineBuilder writes one colour target; the G-buffer needs five.
VkPipeline buildPipeline(VkDevice device, VkPipelineLayout layout, VkShaderModule vert, VkShaderModule frag,
    std::span<const VkFormat> colorFormats, bool depthTest)
{
    const VkPipelineShaderStageCreateInfo stages[2] = {
        vkinit::pipeline_shader_stage_create_info(VK_SHADER_STAGE_VERTEX_BIT, vert),
        vkinit::pipeline_shader_stage_create_info(VK_SHADER_STAGE_FRAGMENT_BIT, frag),
    };

    VkPipelineVertexInputStateCreateInfo vertexInput { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };

    VkPipelineInputAssemblyStateCreateInfo inputAssembly { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewport { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;

    // Counter-clockwise front faces as in OpenGL: the projection flips Y, so the
    // picture and its winding match.
    VkPipelineRasterizationStateCreateInfo raster { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.f;

    VkPipelineMultisampleStateCreateInfo multisample { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    multisample.minSampleShading = 1.f;

    VkPipelineDepthStencilStateCreateInfo depthStencil { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    depthStencil.depthTestEnable = depthTest;
    depthStencil.depthWriteEnable = depthTest;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS;
    depthStencil.maxDepthBounds = 1.f;

    std::vector<VkPipelineColorBlendAttachmentState> blendAttachments(colorFormats.size());
    for (VkPipelineColorBlendAttachmentState& attachment : blendAttachments) {
        attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    }
    VkPipelineColorBlendStateCreateInfo blend { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    blend.attachmentCount = static_cast<uint32_t>(blendAttachments.size());
    blend.pAttachments = blendAttachments.data();

    const VkDynamicState dynamicStates[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE };
    VkPipelineDynamicStateCreateInfo dynamic { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    dynamic.dynamicStateCount = 3;
    dynamic.pDynamicStates = dynamicStates;

    VkPipelineRenderingCreateInfo rendering { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
    rendering.colorAttachmentCount = static_cast<uint32_t>(colorFormats.size());
    rendering.pColorAttachmentFormats = colorFormats.data();
    rendering.depthAttachmentFormat = depthTest ? kDepthFormat : VK_FORMAT_UNDEFINED;

    VkGraphicsPipelineCreateInfo info { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    info.pNext = &rendering;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &inputAssembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depthStencil;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = layout;

    VkPipeline pipeline = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return pipeline;
}

void setViewport(VkCommandBuffer cmd, VkExtent2D extent)
{
    const VkViewport viewport { 0.f, 0.f, static_cast<float>(extent.width), static_cast<float>(extent.height), 0.f, 1.f };
    const VkRect2D scissor { { 0, 0 }, extent };
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);
}

} // namespace

bool DeferredRenderPath::init(VulkanEngine& engine)
{
    const VkDevice device = engine._device;

    const char* names[4] = { "deferred_scene.vert", "deferred_geometry.frag", "deferred_fullscreen.vert", "deferred_lighting.frag" };
    VkShaderModule modules[4] = {};
    bool loaded = true;
    for (int i = 0; i < 4; i++) {
        const std::string file = fmt::format("../shaders/{}.spv", names[i]);
        if (!vkutil::load_shader_module(file.c_str(), device, &modules[i])) {
            fmt::println("Deferred path disabled: cannot load {}", file);
            loaded = false;
        }
    }

    if (loaded) {
        DescriptorLayoutBuilder builder;
        builder.add_binding(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
        for (uint32_t i = 1; i <= 5; i++) {
            builder.add_binding(i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
        }
        _lightingSetLayout = builder.build(device, VK_SHADER_STAGE_FRAGMENT_BIT);

        // The geometry pass uses the engine's own set layout: a uniform buffer plus its texture array.
        const VkPushConstantRange objectRange { kSceneStages, 0, sizeof(ObjectConstants) };
        VkPipelineLayoutCreateInfo layoutInfo = vkinit::pipeline_layout_create_info();
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &engine._gpuSceneDataDescriptorLayout;
        layoutInfo.pushConstantRangeCount = 1;
        layoutInfo.pPushConstantRanges = &objectRange;
        VK_CHECK(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &_sceneLayout));

        layoutInfo.pSetLayouts = &_lightingSetLayout;
        layoutInfo.pushConstantRangeCount = 0;
        VK_CHECK(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &_lightingLayout));

        const VkFormat target[1] = { kColorFormat };
        const VkFormat gBuffer[5] = { kColorFormat, kColorFormat, kColorFormat, kColorFormat, kColorFormat };
        _geometryPipeline = buildPipeline(device, _sceneLayout, modules[0], modules[1], gBuffer, true);
        _lightingPipeline = buildPipeline(device, _lightingLayout, modules[2], modules[3], target, false);
        loaded = _geometryPipeline && _lightingPipeline;

        // Hybrid: the same lighting pass plus shadow rays into the ray tracer's TLAS (set 1).
        VkShaderModule rtModule = VK_NULL_HANDLE;
        if (engine._rayQuerySupported && vkutil::load_shader_module("../shaders/deferred_lighting_rt.frag.spv", device, &rtModule)) {
            builder.clear();
            builder.add_binding(0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR);
            _tlasSetLayout = builder.build(device, VK_SHADER_STAGE_FRAGMENT_BIT);

            const VkDescriptorSetLayout setLayouts[2] = { _lightingSetLayout, _tlasSetLayout };
            layoutInfo.setLayoutCount = 2;
            layoutInfo.pSetLayouts = setLayouts;
            layoutInfo.pushConstantRangeCount = 0;
            VK_CHECK(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &_lightingRtLayout));
            _lightingRtPipeline = buildPipeline(device, _lightingRtLayout, modules[2], rtModule, target, false);
            vkDestroyShaderModule(device, rtModule, nullptr);

            // One set per frame in flight, rewritten every frame it is used
            const VkDescriptorPoolSize poolSize { VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, FRAME_OVERLAP };
            VkDescriptorPoolCreateInfo poolInfo { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
            poolInfo.maxSets = FRAME_OVERLAP;
            poolInfo.poolSizeCount = 1;
            poolInfo.pPoolSizes = &poolSize;
            VK_CHECK(vkCreateDescriptorPool(device, &poolInfo, nullptr, &_tlasPool));
            VkDescriptorSetAllocateInfo allocInfo { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
            allocInfo.descriptorPool = _tlasPool;
            const VkDescriptorSetLayout tlasLayouts[FRAME_OVERLAP] = { _tlasSetLayout, _tlasSetLayout };
            allocInfo.descriptorSetCount = FRAME_OVERLAP;
            allocInfo.pSetLayouts = tlasLayouts;
            VK_CHECK(vkAllocateDescriptorSets(device, &allocInfo, _tlasSets.data()));
        }

        for (AllocatedBuffer& buffer : _frameBuffers) {
            buffer = engine.create_buffer(sizeof(GpuFrame), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VMA_MEMORY_USAGE_CPU_TO_GPU);
        }
    }

    for (VkShaderModule module : modules) {
        if (module) vkDestroyShaderModule(device, module, nullptr);
    }
    if (!loaded) {
        cleanup(engine);
    }
    return loaded;
}

void DeferredRenderPath::cleanup(VulkanEngine& engine)
{
    const VkDevice device = engine._device;
    deleteFramebuffer(engine, false);

    for (VkPipeline* pipeline : { &_geometryPipeline, &_lightingPipeline, &_lightingRtPipeline }) {
        if (*pipeline) vkDestroyPipeline(device, *pipeline, nullptr);
        *pipeline = VK_NULL_HANDLE;
    }
    for (VkPipelineLayout* layout : { &_sceneLayout, &_lightingLayout, &_lightingRtLayout }) {
        if (*layout) vkDestroyPipelineLayout(device, *layout, nullptr);
        *layout = VK_NULL_HANDLE;
    }
    for (VkDescriptorSetLayout* layout : { &_lightingSetLayout, &_tlasSetLayout }) {
        if (*layout) vkDestroyDescriptorSetLayout(device, *layout, nullptr);
        *layout = VK_NULL_HANDLE;
    }
    for (AllocatedBuffer& buffer : _frameBuffers) {
        if (buffer.buffer) engine.destroy_buffer(buffer);
        buffer = {};
    }
    if (_tlasPool) vkDestroyDescriptorPool(device, _tlasPool, nullptr);
    _tlasPool = VK_NULL_HANDLE;
}

void DeferredRenderPath::createFramebuffer(VulkanEngine& engine, VkExtent2D extent)
{
    deleteFramebuffer(engine, true);

    _fboExtent = extent;
    const VkExtent3D size { extent.width, extent.height, 1 };

    // Depth attachment
    _depthTexture = engine.create_image(size, kDepthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);

    // Build G-buffer using the same viewport dimensions
    createGBuffer(engine);
}

// deferred: the images may still be in use by the frame in flight.
void DeferredRenderPath::deleteFramebuffer(VulkanEngine& engine, bool deferred)
{
    std::vector<AllocatedImage> images(_gBuffer.begin(), _gBuffer.end());
    images.push_back(_depthTexture);

    auto release = [&engine, images]() {
        for (const AllocatedImage& image : images) {
            if (image.image) engine.destroy_image(image);
        }
    };
    if (deferred) {
        engine.get_current_frame()._deletionQueue.push_function(release);
    } else {
        release();
    }

    _gBuffer = {};
    _depthTexture = {};
    _fboExtent = { 0, 0 };
}

void DeferredRenderPath::createGBuffer(VulkanEngine& engine)
{
    // Floating-point storage preserves signed geometric data. Position, normal,
    // diffuse, ambient, specular; depth is the existing depth texture.
    const VkExtent3D size { _fboExtent.width, _fboExtent.height, 1 };
    for (AllocatedImage& attachment : _gBuffer) {
        attachment = engine.create_image(size, kColorFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    }
}

void DeferredRenderPath::render(VulkanEngine& engine, VkCommandBuffer cmd, const FrameTarget& target)
{
    assert(target.format == kColorFormat);
    if (target.extent.width == 0 || target.extent.height == 0) return;

    _slot = static_cast<uint32_t>(engine._frameNumber) % FRAME_OVERLAP;

    if (target.extent.width != _fboExtent.width || target.extent.height != _fboExtent.height) {
        createFramebuffer(engine, target.extent);
    }

    uploadLightingUniforms(engine, target.extent);

    // Hybrid: bring the ray tracer's acceleration structure up to date for the shadow rays
    VkAccelerationStructureKHR tlas = VK_NULL_HANDLE;
    if (_rtShadows && _lightingRtPipeline) {
        for (auto& path : engine._renderPaths) {
            if (std::string_view(path->key()) == "rt") tlas = static_cast<RtRenderPath*>(path.get())->prepareAccel(engine, cmd);
        }
    }
    if (tlas) {
        VkWriteDescriptorSetAccelerationStructureKHR accel { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR };
        accel.accelerationStructureCount = 1;
        accel.pAccelerationStructures = &tlas;
        VkWriteDescriptorSet write { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .pNext = &accel };
        write.dstSet = _tlasSets[_slot];
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
        vkUpdateDescriptorSets(engine._device, 1, &write, 0, nullptr);
    }
    _shadowsActive = tlas != VK_NULL_HANDLE;

    // Pass 1: Render geometry into the G-buffer
    transition(cmd, _depthTexture, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
    for (const AllocatedImage& attachment : _gBuffer) {
        transition(cmd, attachment, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    }
    renderScene(engine, cmd);
    for (const AllocatedImage& attachment : _gBuffer) {
        transition(cmd, attachment, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    transition(cmd, _depthTexture, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    // Pass 2: Return to destination framebuffer
    beginTarget(cmd, target);

    renderLightingPass(engine, cmd);
    vkCmdEndRendering(cmd);
}

void DeferredRenderPath::uploadLightingUniforms(VulkanEngine& engine, VkExtent2D extent)
{
    GpuFrame* frame = static_cast<GpuFrame*>(_frameBuffers[_slot].info.pMappedData);

    // Scene camera
    const float aspect = static_cast<float>(extent.width) / static_cast<float>(std::max(1u, extent.height));
    glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(engine._fovYDegrees), aspect, _nearPlane, _farPlane);
    projection[1][1] *= -1.f;
    frame->viewproj = projection * engine.sceneData.view;

    // Camera position for specular lighting
    frame->cameraPos = engine.mainCamera.position;

    // Global lighting coefficients
    frame->ka = _ka;
    frame->kd = _kd;
    frame->ks = _ks;

    // Upload scene lights
    const std::vector<SceneLight>& lights = engine._scene.lights;
    _lightCount = std::min(kMaxLights, static_cast<int>(lights.size()));
    frame->lightCount = _lightCount;
    for (int i = 0; i < _lightCount; i++) {
        frame->lights[i] = toLight(lights[i], _lightScale);
    }
}

void DeferredRenderPath::renderScene(VulkanEngine& engine, VkCommandBuffer cmd)
{
    // G-buffer alpha = 0 for background, 1 for valid geometry (the zero clear value)
    std::array<VkRenderingAttachmentInfo, 5> colors {};
    for (uint32_t i = 0; i < 5; i++) {
        colors[i].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        colors[i].imageView = _gBuffer[i].imageView;
        colors[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colors[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        colors[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    }

    VkRenderingAttachmentInfo depth { .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
    depth.imageView = _depthTexture.imageView;
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depth.clearValue.depthStencil.depth = 1.f;

    VkRenderingInfo info { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO };
    info.renderArea = { { 0, 0 }, _fboExtent };
    info.layerCount = 1;
    info.colorAttachmentCount = 5;
    info.pColorAttachments = colors.data();
    info.pDepthAttachment = &depth;
    vkCmdBeginRendering(cmd, &info);

    // Frame uniforms and the engine's texture array
    uint32_t textureCount = static_cast<uint32_t>(engine.texCache.Cache.size());
    VkDescriptorSetVariableDescriptorCountAllocateInfo countInfo { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO };
    countInfo.descriptorSetCount = 1;
    countInfo.pDescriptorCounts = &textureCount;
    VkDescriptorSet sceneSet = engine.get_current_frame()._frameDescriptors.allocate(engine._device, engine._gpuSceneDataDescriptorLayout, &countInfo);

    DescriptorWriter writer;
    writer.write_buffer(0, _frameBuffers[_slot].buffer, sizeof(GpuFrame), 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
    if (textureCount > 0) {
        VkWriteDescriptorSet textures { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
        textures.dstBinding = 1;
        textures.descriptorCount = textureCount;
        textures.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        textures.pImageInfo = engine.texCache.Cache.data();
        writer.writes.push_back(textures);
    }
    writer.update_set(engine._device, sceneSet);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, _geometryPipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, _sceneLayout, 0, 1, &sceneSet, 0, nullptr);
    setViewport(cmd, _fboExtent);
    vkCmdSetCullMode(cmd, _cullBackFaces ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE);

    // Render each object with its own CTM and material
    VkBuffer lastIndexBuffer = VK_NULL_HANDLE;
    auto draw = [&](const RenderObject& r) {
        if (r.indexBuffer != lastIndexBuffer) {
            lastIndexBuffer = r.indexBuffer;
            vkCmdBindIndexBuffer(cmd, r.indexBuffer, 0, VK_INDEX_TYPE_UINT32);
        }
        const ObjectConstants object = toObject(r);
        vkCmdPushConstants(cmd, _sceneLayout, kSceneStages, 0, sizeof(ObjectConstants), &object);
        vkCmdDrawIndexed(cmd, r.indexCount, 1, r.firstIndex, 0, 0);
    };
    for (const RenderObject& r : engine.drawCommands.OpaqueSurfaces) draw(r);
    for (const RenderObject& r : engine.drawCommands.TransparentSurfaces) draw(r);
    _objectCount = engine.drawCommands.OpaqueSurfaces.size() + engine.drawCommands.TransparentSurfaces.size();

    vkCmdEndRendering(cmd);
}

void DeferredRenderPath::beginTarget(VkCommandBuffer cmd, const FrameTarget& target)
{
    VkRenderingAttachmentInfo color { .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
    color.imageView = target.view;
    color.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.clearValue.color = { { 0.f, 0.f, 0.f, 1.f } };

    VkRenderingInfo info { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO };
    info.renderArea = { { 0, 0 }, target.extent };
    info.layerCount = 1;
    info.colorAttachmentCount = 1;
    info.pColorAttachments = &color;
    vkCmdBeginRendering(cmd, &info);

    // Fullscreen passes do not require depth testing or culling
    setViewport(cmd, target.extent);
    vkCmdSetCullMode(cmd, VK_CULL_MODE_NONE);
}

void DeferredRenderPath::renderLightingPass(VulkanEngine& engine, VkCommandBuffer cmd)
{
    VkDescriptorSet set = engine.get_current_frame()._frameDescriptors.allocate(engine._device, _lightingSetLayout);
    DescriptorWriter writer;
    // Camera and scene lights
    writer.write_buffer(0, _frameBuffers[_slot].buffer, sizeof(GpuFrame), 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
    // Bind G-buffer textures to separate bindings
    for (int i = 0; i < 5; i++) {
        writer.write_image(1 + i, _gBuffer[i].imageView, engine._defaultSamplerNearest, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
    }
    writer.update_set(engine._device, set);

    // Execute lighting shader across the screen
    const VkPipelineLayout layout = _shadowsActive ? _lightingRtLayout : _lightingLayout;
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, _shadowsActive ? _lightingRtPipeline : _lightingPipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
    if (_shadowsActive) vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 1, 1, &_tlasSets[_slot], 0, nullptr);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}

void DeferredRenderPath::drawUi(VulkanEngine& engine)
{
    ImGui::SetNextWindowPos(ImVec2(20.f, 250.f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(340.f, 0.f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Deferred lighting")) {
        ImGui::Text("%d lights, %d objects, %u x %u", _lightCount, static_cast<int>(_objectCount), _fboExtent.width, _fboExtent.height);
        ImGui::Separator();

        ImGui::SliderFloat("ka", &_ka, 0.f, 1.f);
        ImGui::SliderFloat("kd", &_kd, 0.f, 1.f);
        ImGui::SliderFloat("ks", &_ks, 0.f, 1.f);
        ImGui::SliderFloat("Near plane", &_nearPlane, 0.01f, 10.f, "%.2f", ImGuiSliderFlags_Logarithmic);
        ImGui::SliderFloat("Far plane", &_farPlane, 10.f, 1000.f, "%.0f", ImGuiSliderFlags_Logarithmic);
        ImGui::SliderFloat("Light scale", &_lightScale, 0.f, 2.f);
        ImGui::Checkbox("Back-face culling", &_cullBackFaces);
        ImGui::BeginDisabled(!_lightingRtPipeline);
        ImGui::Checkbox("Ray-traced shadows", &_rtShadows);
        ImGui::EndDisabled();
    }
    ImGui::End();
}
