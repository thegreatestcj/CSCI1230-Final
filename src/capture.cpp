#define _CRT_SECURE_NO_WARNINGS
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "vk_engine.h"

#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

// Copies the draw image (RGBA16F, display-ready values) to the CPU and writes a PNG.
bool VulkanEngine::save_screenshot(const std::string& path)
{
    vkDeviceWaitIdle(_device);

    const uint32_t width = _drawExtent.width;
    const uint32_t height = _drawExtent.height;
    AllocatedBuffer readback = create_buffer(static_cast<size_t>(width) * height * 8, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VMA_MEMORY_USAGE_GPU_TO_CPU);

    // The frame leaves the draw image in TRANSFER_SRC_OPTIMAL after the blit to the swapchain.
    immediate_submit([&](VkCommandBuffer cmd) {
        VkBufferImageCopy region {};
        region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        region.imageExtent = { width, height, 1 };
        vkCmdCopyImageToBuffer(cmd, _drawImage.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buffer, 1, &region);
    });

    const auto* source = static_cast<const uint16_t*>(readback.info.pMappedData);
    std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 3);
    for (size_t i = 0; i < static_cast<size_t>(width) * height; ++i) {
        for (int c = 0; c < 3; ++c) {
            const float value = std::clamp(glm::unpackHalf1x16(source[i * 4 + c]), 0.f, 1.f);
            pixels[i * 3 + c] = static_cast<uint8_t>(value * 255.f + 0.5f);
        }
    }
    destroy_buffer(readback);

    const std::filesystem::path file(path);
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path());
    }
    return stbi_write_png(path.c_str(), static_cast<int>(width), static_cast<int>(height), 3, pixels.data(), static_cast<int>(width) * 3) != 0;
}

void VulkanEngine::finish_capture()
{
    vkDeviceWaitIdle(_device);

    const double frameMs = _captureFrameSamples > 0 ? _captureFrameMsSum / _captureFrameSamples : stats.frametime;
    IRenderPath* path = active_render_path();
    const std::string pathStats = path ? path->statsJson() : std::string();

    std::string json = fmt::format(
        "{{\"scene\": \"{}\", \"scene_size\": {}, \"renderer\": \"{}\", \"width\": {}, \"height\": {}, \"frames\": {}, \"avg_frame_ms\": {:.4f}",
        _scene.name, options.sceneSize, path ? path->key() : "forward", _drawExtent.width, _drawExtent.height, _frameNumber, frameMs);
    json += fmt::format(
        ", \"elapsed_s\": {:.5f}, \"clamped_s\": {:.5f}, \"camera\": [{:.5f}, {:.5f}, {:.5f}], \"camera_pitch\": {:.5f}, \"camera_yaw\": {:.5f}, \"camera_speed\": {:.4f}",
        _runSeconds, _clampedSeconds, mainCamera.position.x, mainCamera.position.y, mainCamera.position.z, mainCamera.pitch, mainCamera.yaw, mainCamera.speed);
    if (!pathStats.empty()) {
        json += ", " + pathStats;
    }
    json += "}";
    fmt::println("[capture] {}", json);

    if (!options.statsPath.empty()) {
        const std::filesystem::path file(options.statsPath);
        if (file.has_parent_path()) {
            std::filesystem::create_directories(file.parent_path());
        }
        std::ofstream(options.statsPath) << json << "\n";
    }
    if (!options.screenshotPath.empty()) {
        const bool ok = save_screenshot(options.screenshotPath);
        fmt::println("[capture] screenshot {} {}", options.screenshotPath, ok ? "written" : "FAILED");
    }
}

// Queues the input given by --hold and --look as ordinary SDL events, so a
// hidden run goes through the same event handling as a person at the window.
void VulkanEngine::push_scripted_input()
{
    static const std::pair<const char*, SDL_Scancode> kKeys[] = {
        { "w", SDL_SCANCODE_W }, { "a", SDL_SCANCODE_A }, { "s", SDL_SCANCODE_S }, { "d", SDL_SCANCODE_D },
        { "q", SDL_SCANCODE_Q }, { "e", SDL_SCANCODE_E }, { "space", SDL_SCANCODE_SPACE },
        { "shift", SDL_SCANCODE_LSHIFT },
    };

    std::stringstream names(options.heldKeys);
    std::string name;
    while (std::getline(names, name, ',')) {
        for (const auto& [keyName, scancode] : kKeys) {
            if (name == keyName) {
                SDL_Event e {};
                e.type = SDL_KEYDOWN;
                e.key.state = SDL_PRESSED;
                e.key.keysym.scancode = scancode;
                e.key.keysym.sym = SDL_GetKeyFromScancode(scancode);
                SDL_PushEvent(&e);
            }
        }
    }

    if (options.lookX != 0 || options.lookY != 0) {
        SDL_Event press {};
        press.type = SDL_MOUSEBUTTONDOWN;
        press.button.button = SDL_BUTTON_RIGHT;
        press.button.state = SDL_PRESSED;
        SDL_PushEvent(&press);

        SDL_Event move {};
        move.type = SDL_MOUSEMOTION;
        move.motion.state = SDL_BUTTON_RMASK;
        move.motion.xrel = options.lookX;
        move.motion.yrel = options.lookY;
        SDL_PushEvent(&move);

        SDL_Event release {};
        release.type = SDL_MOUSEBUTTONUP;
        release.button.button = SDL_BUTTON_RIGHT;
        release.button.state = SDL_RELEASED;
        SDL_PushEvent(&release);
    }
}
