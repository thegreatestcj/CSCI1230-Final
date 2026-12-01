#pragma once

#include <vk_types.h>

class VulkanEngine;

// The image a render path draws into: the engine's HDR draw image, in GENERAL
// layout on entry and on exit.
struct FrameTarget {
    VkImage image;
    VkImageView view;
    VkExtent2D extent;
    VkFormat format;
};

// A self-contained way of drawing the frame (ray tracing, deferred, ...). The
// engine's built-in forward pass is used when no path is selected. Each path
// lives in its own files and is registered in VulkanEngine::init_render_paths().
class IRenderPath {
public:
    virtual ~IRenderPath() = default;

    virtual const char* name() const = 0;
    virtual const char* key() const = 0; // command line name, e.g. --renderer rt
    virtual bool init(VulkanEngine& engine) = 0;
    virtual void cleanup(VulkanEngine& engine) = 0;

    // Reads the frame's objects from engine.drawCommands and draws into target.
    virtual void render(VulkanEngine& engine, VkCommandBuffer cmd, const FrameTarget& target) = 0;

    virtual void drawUi(VulkanEngine& engine) { }
    virtual bool applyOption(const std::string& key, const std::string& value) { return false; }
    // Extra fields for the capture-mode stats file, as a JSON object body.
    virtual std::string statsJson() const { return {}; }
};
