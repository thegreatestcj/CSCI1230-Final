#pragma once

#include "rt_vk.h"

namespace rt {

// One BLAS per MeshDesc, one TLAS over all instances.
class SceneAccel {
public:
    void init(const Context* ctx, const Dispatch* vk);
    void destroy();

    // Full build. The caller makes sure the GPU is not using the old structures.
    void build(const SceneDesc& scene, Stats& stats);

    // Records a TLAS rebuild with new transforms (same instance count and order as build()).
    void cmdRebuildTlas(VkCommandBuffer cmd, uint32_t frameSlot, const std::vector<InstanceDesc>& instances);

    VkAccelerationStructureKHR tlas() const { return _tlas.handle; }

private:
    struct Accel {
        VkAccelerationStructureKHR handle = VK_NULL_HANDLE;
        Buffer storage;
        VkDeviceAddress address = 0;
    };

    Accel createAccel(VkAccelerationStructureTypeKHR type, VkDeviceSize size);
    void destroyAccel(Accel& accel);
    void buildBlases(const SceneDesc& scene, Stats& stats);
    void createTlas(uint32_t instanceCount);
    void writeInstances(uint32_t frameSlot, const std::vector<InstanceDesc>& instances);

    const Context* _ctx = nullptr;
    const Dispatch* _vk = nullptr;
    VkDeviceSize _scratchAlignment = 1;

    std::vector<Accel> _blas;
    std::vector<uint8_t> _instanceMask;
    std::vector<uint8_t> _instanceCutout;
    Accel _tlas;
    Buffer _tlasScratch;
    std::vector<Buffer> _instanceBuffers; // one per frame in flight
    uint32_t _instanceCount = 0;
};

} // namespace rt
