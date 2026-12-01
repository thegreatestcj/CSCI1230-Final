#pragma once

#include "render_path.h"

#include <rt_raytracer.h>

// Engine-side adapter for the ray tracing module: the only file pair that knows
// both the engine's types and rt:: types.
class RtRenderPath : public IRenderPath {
public:
    const char* name() const override { return "Ray tracing (Vulkan KHR)"; }
    const char* key() const override { return "rt"; }

    bool init(VulkanEngine& engine) override;
    void cleanup(VulkanEngine& engine) override;
    void render(VulkanEngine& engine, VkCommandBuffer cmd, const FrameTarget& target) override;
    void drawUi(VulkanEngine& engine) override;
    bool applyOption(const std::string& key, const std::string& value) override;
    std::string statsJson() const override;

private:
    void syncScene(VulkanEngine& engine);

    rt::RayTracer _tracer;
    std::vector<rt::InstanceDesc> _instances;
    uint64_t _sceneVersion { ~0ull };
    size_t _objectCount { 0 };

    double _traceMsSum { 0.0 };
    double _tlasMsSum { 0.0 };
    uint32_t _traceMsSamples { 0 };
    uint32_t _framesRendered { 0 };
};
