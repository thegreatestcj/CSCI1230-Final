#pragma once

#include <vk_types.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

struct LoadedGLTF;
class VulkanEngine;

struct SceneLight {
    enum class Type { Directional, Point, Spot };

    Type type { Type::Point };
    glm::vec3 position { 0.f };
    glm::vec3 direction { 0.f, -1.f, 0.f };
    glm::vec3 color { 1.f };
    float intensity { 1.f };
    float radius { 0.f }; // size of the emitter, used for soft shadows
    float innerAngle { 0.3f };
    float outerAngle { 0.5f };
};

struct SceneItem {
    std::shared_ptr<LoadedGLTF> content;
    glm::mat4 transform { 1.f };
};

// Everything one scene consists of. Render paths read lights from here and
// geometry from the engine's DrawContext.
struct Scene {
    std::string name;
    std::vector<SceneItem> items;
    std::vector<SceneLight> lights;

    glm::vec3 cameraPosition { 0.f };
    float cameraPitch { 0.f };
    float cameraYaw { 0.f };
    float cameraSpeed { 30.f }; // world units per second

    std::function<void(Scene&, float seconds)> animate;
};

// Scene names: structure, sponza, cornell, shapes, grid, unique, lights, animated, empty, or gltf:<path>.
// size is the scene's own object count (0 = default).
std::vector<std::string> sceneNames();
Scene makeScene(VulkanEngine& engine, const std::string& name, int size);
