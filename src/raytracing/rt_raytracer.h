#pragma once

#include "rt_accel.h"

#include <string>

namespace rt {

// Hardware ray tracer: owns the acceleration structures, the ray tracing pipeline,
// its shader binding table and the accumulation image.
class RayTracer {
public:
    bool init(const Context& ctx, const std::string& shaderDir);
    void cleanup();

    // Replaces the whole scene. The caller makes sure the GPU is idle.
    void setScene(const SceneDesc& scene);
    // New transforms for the same instances; the TLAS is rebuilt in the next render().
    void updateInstances(const std::vector<InstanceDesc>& instances);
    void setLights(const std::vector<LightDesc>& lights);
    void resetAccumulation() { _resetRequested = true; }

    // target: R16G16B16A16_SFLOAT image with STORAGE usage, in GENERAL layout.
    void render(VkCommandBuffer cmd, VkImageView targetView, VkExtent2D extent, const CameraDesc& camera);

    // For a renderer that traces against this scene itself (ray queries): records
    // the pending TLAS rebuild and returns the structure, null without a scene.
    VkAccelerationStructureKHR prepareAccel(VkCommandBuffer cmd);

    bool hasScene() const { return _sceneReady; }
    const Stats& stats() const { return _stats; }

    Settings settings;

    static constexpr uint32_t kMaxLights = 256;
    static constexpr uint32_t kMaxTextures = 4096;

private:
    bool createPipeline(const std::string& shaderDir);
    void createShaderBindingTable();
    void createAccumulationImage(VkExtent2D extent);
    void destroyAccumulationImage();
    void rebuildDescriptors();
    void readTimestamps(uint32_t slot);

    Context _ctx;
    Dispatch _vk;
    SceneAccel _accel;

    VkDescriptorSetLayout _setLayout = VK_NULL_HANDLE;
    VkPipelineLayout _pipelineLayout = VK_NULL_HANDLE;
    VkPipeline _pipeline = VK_NULL_HANDLE;
    VkDescriptorPool _descriptorPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> _sets;

    Buffer _sbt;
    VkStridedDeviceAddressRegionKHR _raygenRegion {};
    VkStridedDeviceAddressRegionKHR _missRegion {};
    VkStridedDeviceAddressRegionKHR _hitRegion {};
    VkStridedDeviceAddressRegionKHR _callableRegion {};

    std::vector<Buffer> _frameBuffers;
    std::vector<Buffer> _lightBuffers;
    Buffer _instanceData;
    Buffer _materialData;
    std::vector<VkDescriptorImageInfo> _textures;

    VkImage _accumImage = VK_NULL_HANDLE;
    VmaAllocation _accumAllocation = VK_NULL_HANDLE;
    VkImageView _accumView = VK_NULL_HANDLE;
    VkImageView _targetView = VK_NULL_HANDLE;
    VkExtent2D _extent {};

    VkQueryPool _queryPool = VK_NULL_HANDLE;
    std::vector<bool> _queryWritten;
    float _timestampPeriodNs = 1.f;

    std::vector<InstanceDesc> _instances;
    std::vector<LightDesc> _lights;
    bool _instancesDirty = false;
    bool _sceneReady = false;
    bool _resetRequested = true;

    CameraDesc _lastCamera;
    Settings _lastSettings;
    uint32_t _frameCounter = 0;
    uint32_t _accumulatedFrames = 0;
    Stats _stats;
};

} // namespace rt
