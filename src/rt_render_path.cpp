#include "rt_render_path.h"

#include "scenes/scene.h"
#include "vk_engine.h"

#include "imgui.h"

#include <fmt/format.h>

#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <map>
#include <tuple>
#include <unordered_map>

static_assert(sizeof(rt::Vertex) == sizeof(Vertex));
static_assert(offsetof(rt::Vertex, normal) == offsetof(Vertex, normal));
static_assert(offsetof(rt::Vertex, color) == offsetof(Vertex, color));

namespace {

rt::LightDesc toRtLight(const SceneLight& light)
{
    rt::LightDesc out;
    switch (light.type) {
    case SceneLight::Type::Directional: out.type = rt::LightType::Directional; break;
    case SceneLight::Type::Point: out.type = rt::LightType::Point; break;
    case SceneLight::Type::Spot: out.type = rt::LightType::Spot; break;
    }
    out.position = light.position;
    out.direction = light.direction;
    out.color = light.color;
    out.intensity = light.intensity;
    out.radius = light.radius;
    out.innerAngle = light.innerAngle;
    out.outerAngle = light.outerAngle;
    return out;
}

rt::MaterialDesc toRtMaterial(const GLTFMaterial* material)
{
    rt::MaterialDesc out;
    if (!material) {
        return out;
    }
    const MaterialParams& p = material->params;
    out.baseColor = p.baseColor;
    out.emissive = p.emissive;
    out.metallic = p.metallic;
    out.roughness = p.roughness;
    out.transmission = p.transmission;
    out.ior = p.ior;
    out.colorTexture = p.hasColorTexture ? static_cast<int32_t>(p.colorTexID) : -1;
    out.alphaCutoff = p.alphaCutoff;
    return out;
}

} // namespace

bool RtRenderPath::init(VulkanEngine& engine)
{
    if (!engine._rayTracingSupported) {
        fmt::println("Ray tracing path disabled: the GPU or driver lacks the KHR ray tracing extensions");
        return false;
    }

    rt::Context ctx;
    ctx.physicalDevice = engine._chosenGPU;
    ctx.device = engine._device;
    ctx.allocator = engine._allocator;
    ctx.framesInFlight = FRAME_OVERLAP;
    ctx.immediateSubmit = [&engine](std::function<void(VkCommandBuffer)>&& fn) { engine.immediate_submit(std::move(fn)); };
    return _tracer.init(ctx, "../shaders/rt/");
}

void RtRenderPath::cleanup(VulkanEngine& engine)
{
    _tracer.cleanup();
}

// Turns the frame's draw list into the module's scene description. A full
// rebuild happens only when the scene itself changed; otherwise just transforms.
void RtRenderPath::syncScene(VulkanEngine& engine)
{
    const DrawContext& draw = engine.drawCommands;
    const size_t count = draw.OpaqueSurfaces.size() + draw.TransparentSurfaces.size();

    auto forEachObject = [&](auto&& fn) {
        size_t i = 0;
        for (const RenderObject& r : draw.OpaqueSurfaces) fn(i++, r);
        for (const RenderObject& r : draw.TransparentSurfaces) fn(i++, r);
    };

    if (engine._sceneVersion != _sceneVersion || count != _objectCount) {
        rt::SceneDesc scene;
        scene.instances.resize(count);
        std::map<std::tuple<VkDeviceAddress, VkDeviceAddress, uint32_t, uint32_t>, uint32_t> meshIds;
        std::unordered_map<const GLTFMaterial*, uint32_t> materialIds;

        forEachObject([&](size_t i, const RenderObject& r) {
            auto meshKey = std::make_tuple(r.vertexBufferAddress, r.indexBufferAddress, r.firstIndex, r.indexCount);
            auto [meshIt, newMesh] = meshIds.try_emplace(meshKey, static_cast<uint32_t>(scene.meshes.size()));
            if (newMesh) {
                scene.meshes.push_back({ r.vertexBufferAddress, r.indexBufferAddress, r.vertexCount, r.firstIndex, r.indexCount });
            }
            auto [materialIt, newMaterial] = materialIds.try_emplace(r.sourceMaterial, static_cast<uint32_t>(scene.materials.size()));
            if (newMaterial) {
                scene.materials.push_back(toRtMaterial(r.sourceMaterial));
            }
            scene.instances[i] = { meshIt->second, materialIt->second, r.transform };
        });
        scene.textures = engine.texCache.Cache;

        vkDeviceWaitIdle(engine._device);
        _tracer.setScene(scene);

        _instances = std::move(scene.instances);
        _sceneVersion = engine._sceneVersion;
        _objectCount = count;

        const rt::Stats& stats = _tracer.stats();
        fmt::println("[rt] scene '{}': {} instances, {} BLAS, {} triangles ({} unique), BLAS {:.1f} ms, TLAS {:.1f} ms, {:.1f} MB",
            engine._scene.name, stats.instanceCount, stats.blasCount, stats.triangleCount, stats.uniqueTriangleCount,
            stats.blasBuildMs, stats.tlasBuildMs, stats.accelMemoryBytes / (1024.0 * 1024.0));
        return;
    }

    bool moved = false;
    forEachObject([&](size_t i, const RenderObject& r) {
        if (_instances[i].transform != r.transform) {
            _instances[i].transform = r.transform;
            moved = true;
        }
    });
    if (moved) {
        _tracer.updateInstances(_instances);
    }
}

void RtRenderPath::render(VulkanEngine& engine, VkCommandBuffer cmd, const FrameTarget& target)
{
    assert(target.format == VK_FORMAT_R16G16B16A16_SFLOAT);
    syncScene(engine);

    std::vector<rt::LightDesc> lights;
    lights.reserve(engine._scene.lights.size());
    for (const SceneLight& light : engine._scene.lights) {
        lights.push_back(toRtLight(light));
    }
    _tracer.setLights(lights);

    rt::CameraDesc camera;
    camera.viewInverse = glm::inverse(engine.sceneData.view);
    camera.tanHalfFovY = std::tan(glm::radians(engine._fovYDegrees) * 0.5f);
    camera.aspect = static_cast<float>(target.extent.width) / static_cast<float>(target.extent.height);

    _tracer.render(cmd, target.view, target.extent, camera);

    // Skip the first frames so the average is not skewed by warm-up.
    if (++_framesRendered > 8 && _tracer.stats().gpuTraceMs > 0.f) {
        _traceMsSum += _tracer.stats().gpuTraceMs;
        _traceMsMax = std::max<double>(_traceMsMax, _tracer.stats().gpuTraceMs);
        _tlasMsSum += _tracer.stats().gpuTlasRebuildMs;
        _traceMsSamples++;
    }
}

void RtRenderPath::drawUi(VulkanEngine& engine)
{
    if (ImGui::Begin("Ray tracing")) {
        rt::Settings& s = _tracer.settings;
        const rt::Stats& stats = _tracer.stats();

        ImGui::Text("trace %.2f ms, TLAS rebuild %.2f ms (GPU)", stats.gpuTraceMs, stats.gpuTlasRebuildMs);
        ImGui::Text("%u instances, %u BLAS", stats.instanceCount, stats.blasCount);
        ImGui::Text("%llu triangles (%llu unique)", static_cast<unsigned long long>(stats.triangleCount),
            static_cast<unsigned long long>(stats.uniqueTriangleCount));
        ImGui::Text("build: BLAS %.1f ms, TLAS %.1f ms, %.1f MB", stats.blasBuildMs, stats.tlasBuildMs,
            stats.accelMemoryBytes / (1024.0 * 1024.0));
        ImGui::Text("accumulated frames %u", stats.accumulatedFrames);
        ImGui::Separator();

        ImGui::SliderInt("Max bounces", &s.maxBounces, 0, 16);
        ImGui::SliderInt("Samples per pixel", &s.samplesPerPixel, 1, 16);
        ImGui::Checkbox("Accumulate", &s.accumulate);
        ImGui::SameLine();
        ImGui::Checkbox("Anti-aliasing", &s.antialias);
        ImGui::Checkbox("Shadows", &s.shadows);
        ImGui::SameLine();
        ImGui::Checkbox("Soft", &s.softShadows);
        ImGui::SliderInt("Shadow samples", &s.shadowSamples, 1, 16);
        ImGui::SliderFloat("Light size scale", &s.lightRadiusScale, 0.f, 5.f);
        ImGui::Checkbox("Reflections", &s.reflections);
        ImGui::SameLine();
        ImGui::Checkbox("Refraction", &s.refraction);
        ImGui::Checkbox("Cut-out materials", &s.cutouts);
        ImGui::Checkbox("Global illumination", &s.globalIllumination);
        ImGui::SliderInt("AO samples", &s.aoSamples, 0, 16);
        ImGui::SliderFloat("AO radius", &s.aoRadius, 0.05f, 10.f);
        ImGui::SliderFloat("Aperture", &s.aperture, 0.f, 1.f);
        ImGui::SliderFloat("Focus distance", &s.focusDistance, 0.5f, 100.f);
        ImGui::ColorEdit3("Ambient", &s.ambient.x);
        ImGui::ColorEdit3("Sky colour", &s.skyColor.x);
        ImGui::SliderFloat("Sky intensity", &s.skyIntensity, 0.f, 5.f);
        ImGui::SliderFloat("Exposure", &s.exposure, 0.1f, 5.f);
        ImGui::Checkbox("Tone mapping", &s.tonemap);
        const char* views[] = { "Shaded", "Normals", "Base colour", "Depth", "Ambient occlusion" };
        ImGui::Combo("View", &s.debugView, views, IM_ARRAYSIZE(views));
    }
    ImGui::End();
}

bool RtRenderPath::applyOption(const std::string& key, const std::string& value)
{
    rt::Settings& s = _tracer.settings;
    const float f = std::strtof(value.c_str(), nullptr);
    const int i = static_cast<int>(f);
    const bool on = i != 0;

    if (key == "bounces") s.maxBounces = i;
    else if (key == "spp") s.samplesPerPixel = i;
    else if (key == "accumulate") s.accumulate = on;
    else if (key == "aa") s.antialias = on;
    else if (key == "shadows") s.shadows = on;
    else if (key == "soft") s.softShadows = on;
    else if (key == "shadow_samples") s.shadowSamples = i;
    else if (key == "light_radius") s.lightRadiusScale = f;
    else if (key == "reflections") s.reflections = on;
    else if (key == "refraction") s.refraction = on;
    else if (key == "cutouts") s.cutouts = on;
    else if (key == "gi") s.globalIllumination = on;
    else if (key == "ao") s.aoSamples = i;
    else if (key == "ao_radius") s.aoRadius = f;
    else if (key == "aperture") s.aperture = f;
    else if (key == "focus") s.focusDistance = f;
    else if (key == "ambient") s.ambient = glm::vec3(f);
    else if (key == "sky") s.skyIntensity = f;
    else if (key == "exposure") s.exposure = f;
    else if (key == "tonemap") s.tonemap = on;
    else if (key == "debug") s.debugView = i;
    else return false;
    return true;
}

std::string RtRenderPath::statsJson() const
{
    const rt::Stats& stats = _tracer.stats();
    const double traceMs = _traceMsSamples > 0 ? _traceMsSum / _traceMsSamples : stats.gpuTraceMs;
    const double tlasMs = _traceMsSamples > 0 ? _tlasMsSum / _traceMsSamples : stats.gpuTlasRebuildMs;
    return fmt::format(
        "\"gpu_trace_ms\": {:.4f}, \"gpu_trace_ms_max\": {:.4f}, \"gpu_tlas_rebuild_ms\": {:.4f}, \"instances\": {}, \"blas_count\": {}, \"triangles\": {}, \"unique_triangles\": {}, "
        "\"blas_build_ms\": {:.3f}, \"tlas_build_ms\": {:.3f}, \"accel_mb\": {:.3f}, \"accumulated_frames\": {}",
        traceMs, _traceMsMax, tlasMs, stats.instanceCount, stats.blasCount, stats.triangleCount, stats.uniqueTriangleCount,
        stats.blasBuildMs, stats.tlasBuildMs, stats.accelMemoryBytes / (1024.0 * 1024.0), stats.accumulatedFrames);
}
