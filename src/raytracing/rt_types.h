#pragma once

#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <vector>

// Public data types of the ray tracing module. Nothing here depends on the engine.
namespace rt {

struct Context {
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VmaAllocator allocator = VK_NULL_HANDLE;
    uint32_t framesInFlight = 2;
    std::function<void(std::function<void(VkCommandBuffer)>&&)> immediateSubmit;
};

// Vertex layout read by the hit shader (std430, 48 bytes).
struct Vertex {
    glm::vec3 position;
    float u;
    glm::vec3 normal;
    float v;
    glm::vec4 color;
};

struct MeshDesc {
    VkDeviceAddress vertexAddress = 0;
    VkDeviceAddress indexAddress = 0; // uint32 indices
    uint32_t vertexCount = 0;
    uint32_t firstIndex = 0;
    uint32_t indexCount = 0;

    bool operator==(const MeshDesc&) const = default;
};

struct MaterialDesc {
    glm::vec4 baseColor { 1.f };
    glm::vec3 emissive { 0.f };
    float metallic = 0.f;
    float roughness = 1.f;
    float transmission = 0.f;
    float ior = 1.5f;
    int32_t colorTexture = -1; // index into SceneDesc::textures, -1 = none
    float alphaCutoff = 0.f; // > 0: cut-out material, texels with less alpha are holes

    bool operator==(const MaterialDesc&) const = default;
};

struct InstanceDesc {
    uint32_t mesh = 0;
    uint32_t material = 0;
    glm::mat4 transform { 1.f };
};

enum class LightType : uint32_t { Directional = 0, Point = 1, Spot = 2 };

struct LightDesc {
    LightType type = LightType::Point;
    glm::vec3 position { 0.f };
    glm::vec3 direction { 0.f, -1.f, 0.f };
    glm::vec3 color { 1.f };
    float intensity = 1.f;
    float radius = 0.f; // sphere radius (point/spot) or angular radius in radians (directional)
    float innerAngle = 0.3f;
    float outerAngle = 0.5f;

    bool operator==(const LightDesc&) const = default;
};

struct SceneDesc {
    std::vector<MeshDesc> meshes;
    std::vector<MaterialDesc> materials;
    std::vector<InstanceDesc> instances;
    std::vector<VkDescriptorImageInfo> textures;
};

struct CameraDesc {
    glm::mat4 viewInverse { 1.f };
    float tanHalfFovY = 0.7f;
    float aspect = 1.f;

    bool operator==(const CameraDesc&) const = default;
};

enum class DebugView : int { Shaded = 0, Normals, BaseColor, Depth, AmbientOcclusion };

struct Settings {
    int maxBounces = 4;
    int samplesPerPixel = 1;
    bool accumulate = true;
    bool antialias = true;
    bool shadows = true;
    bool softShadows = false;
    int shadowSamples = 1;
    float lightRadiusScale = 1.f;
    bool reflections = true;
    bool refraction = true;
    bool cutouts = true; // alpha-masked materials have holes
    bool globalIllumination = false;
    int aoSamples = 0;
    float aoRadius = 1.f;
    float aperture = 0.f;
    float focusDistance = 10.f;
    glm::vec3 ambient { 0.03f };
    glm::vec3 skyColor { 0.45f, 0.65f, 1.0f };
    float skyIntensity = 1.f;
    float exposure = 1.f;
    bool tonemap = true;
    int debugView = 0;

    bool operator==(const Settings&) const = default;
};

struct Stats {
    uint32_t blasCount = 0;
    uint32_t instanceCount = 0;
    uint64_t triangleCount = 0; // sum over instances
    uint64_t uniqueTriangleCount = 0; // sum over BLASes
    uint64_t accelMemoryBytes = 0;
    float blasBuildMs = 0.f;
    float tlasBuildMs = 0.f;
    float gpuTraceMs = 0.f;
    float gpuTlasRebuildMs = 0.f; // 0 when the last frame did not rebuild
    uint32_t accumulatedFrames = 0;
};

} // namespace rt
