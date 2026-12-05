#pragma once

#include "render_path.h"

#include <array>

// The two passes of Noah's OpenGL deferred renderer (deferred-gl/src/realtime.cpp)
// in Vulkan: G-buffer, then its lighting shader, with shadow rays traced into the
// ray tracer's acceleration structure. Function names are kept where possible.
class DeferredRenderPath : public IRenderPath {
public:
    const char* name() const override { return "Deferred lighting + ray-traced shadows"; }
    const char* key() const override { return "deferred"; }

    bool init(VulkanEngine& engine) override;
    void cleanup(VulkanEngine& engine) override;
    void render(VulkanEngine& engine, VkCommandBuffer cmd, const FrameTarget& target) override;
    void drawUi(VulkanEngine& engine) override;

private:
    void createFramebuffer(VulkanEngine& engine, VkExtent2D extent);
    void deleteFramebuffer(VulkanEngine& engine, bool deferred);
    void createGBuffer(VulkanEngine& engine);

    void uploadLightingUniforms(VulkanEngine& engine, VkExtent2D extent);
    void renderScene(VulkanEngine& engine, VkCommandBuffer cmd);
    void renderLightingPass(VulkanEngine& engine, VkCommandBuffer cmd);
    void beginTarget(VkCommandBuffer cmd, const FrameTarget& target);

    // Scene-wide Phong coefficients and planes: the OpenGL project reads them
    // from its scene file and settings panel.
    float _ka { 0.3f };
    float _kd { 1.f };
    float _ks { 0.5f };
    float _nearPlane { 0.1f };
    float _farPlane { 100.f };
    float _lightScale { 0.318f };
    bool _cullBackFaces { true };
    bool _rtShadows { true }; // hybrid: shadow rays in the lighting pass, when the GPU has ray queries

    VkDescriptorSetLayout _lightingSetLayout { VK_NULL_HANDLE };
    VkPipelineLayout _sceneLayout { VK_NULL_HANDLE };
    VkPipelineLayout _lightingLayout { VK_NULL_HANDLE };
    VkPipeline _geometryPipeline { VK_NULL_HANDLE };
    VkPipeline _lightingPipeline { VK_NULL_HANDLE };

    AllocatedImage _depthTexture {};
    VkExtent2D _fboExtent { 0, 0 };

    // G-buffer attachments: position, normal, diffuse, ambient, specular
    std::array<AllocatedImage, 5> _gBuffer {};

    std::array<AllocatedBuffer, 2> _frameBuffers {};
    uint32_t _slot { 0 };
    int _lightCount { 0 };
    size_t _objectCount { 0 };

    VkDescriptorSetLayout _tlasSetLayout { VK_NULL_HANDLE };
    VkPipelineLayout _lightingRtLayout { VK_NULL_HANDLE };
    VkPipeline _lightingRtPipeline { VK_NULL_HANDLE };
    VkDescriptorPool _tlasPool { VK_NULL_HANDLE };
    std::array<VkDescriptorSet, 2> _tlasSets {};
    bool _shadowsActive { false };
};
