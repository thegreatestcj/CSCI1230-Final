#include "scene.h"

#include "vk_engine.h"
#include "vk_loader.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/packing.hpp>
#include <glm/gtx/transform.hpp>

#include <cassert>
#include <cfloat>
#include <cmath>
#include <filesystem>
#include <random>

namespace {

using Vertices = std::vector<Vertex>;
using Indices = std::vector<uint32_t>;

struct Geometry {
    Vertices vertices;
    Indices indices;
};

Vertex makeVertex(glm::vec3 position, glm::vec3 normal, glm::vec2 uv)
{
    Vertex v;
    v.position = position;
    v.normal = normal;
    v.uv_x = uv.x;
    v.uv_y = uv.y;
    v.color = glm::vec4(1.f);
    return v;
}

void addQuad(Geometry& g, glm::vec3 origin, glm::vec3 u, glm::vec3 v, float uvScale = 1.f)
{
    const uint32_t base = static_cast<uint32_t>(g.vertices.size());
    const glm::vec3 n = glm::normalize(glm::cross(u, v));
    g.vertices.push_back(makeVertex(origin, n, { 0.f, 0.f }));
    g.vertices.push_back(makeVertex(origin + u, n, { uvScale, 0.f }));
    g.vertices.push_back(makeVertex(origin + u + v, n, { uvScale, uvScale }));
    g.vertices.push_back(makeVertex(origin + v, n, { 0.f, uvScale }));
    g.indices.insert(g.indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
}

// Unit square in the XZ plane, facing +Y.
Geometry makePlane(float uvScale)
{
    Geometry g;
    addQuad(g, { -0.5f, 0.f, 0.5f }, { 1.f, 0.f, 0.f }, { 0.f, 0.f, -1.f }, uvScale);
    return g;
}

Geometry makeCube()
{
    Geometry g;
    const float h = 0.5f;
    addQuad(g, { -h, -h, h }, { 1, 0, 0 }, { 0, 1, 0 });
    addQuad(g, { h, -h, -h }, { -1, 0, 0 }, { 0, 1, 0 });
    addQuad(g, { h, -h, h }, { 0, 0, -1 }, { 0, 1, 0 });
    addQuad(g, { -h, -h, -h }, { 0, 0, 1 }, { 0, 1, 0 });
    addQuad(g, { -h, h, h }, { 1, 0, 0 }, { 0, 0, -1 });
    addQuad(g, { -h, -h, -h }, { 1, 0, 0 }, { 0, 0, 1 });
    return g;
}

// Radius 0.5. A non-zero seed displaces the surface so every seed gives a different mesh.
Geometry makeSphere(int slices, int stacks, uint32_t seed = 0)
{
    Geometry g;
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> phase(0.f, glm::two_pi<float>());
    std::uniform_int_distribution<int> frequency(2, 6);
    const float p1 = phase(rng), p2 = phase(rng);
    const float f1 = static_cast<float>(frequency(rng)), f2 = static_cast<float>(frequency(rng));

    for (int i = 0; i <= stacks; ++i) {
        const float v = static_cast<float>(i) / stacks;
        const float phi = v * glm::pi<float>();
        for (int j = 0; j <= slices; ++j) {
            const float u = static_cast<float>(j) / slices;
            const float theta = u * glm::two_pi<float>();
            const glm::vec3 n(std::sin(phi) * std::cos(theta), std::cos(phi), std::sin(phi) * std::sin(theta));
            float radius = 0.5f;
            if (seed != 0) {
                radius *= 1.f + 0.18f * std::sin(f1 * theta + p1) * std::sin(f2 * phi + p2) * std::sin(phi);
            }
            g.vertices.push_back(makeVertex(n * radius, n, { u, v }));
        }
    }
    for (int i = 0; i < stacks; ++i) {
        for (int j = 0; j < slices; ++j) {
            const uint32_t a = i * (slices + 1) + j;
            const uint32_t b = a + slices + 1;
            g.indices.insert(g.indices.end(), { a, a + 1, b, a + 1, b + 1, b });
        }
    }
    return g;
}

void addDisk(Geometry& g, float y, float normalY, int slices)
{
    const uint32_t centre = static_cast<uint32_t>(g.vertices.size());
    const glm::vec3 n(0.f, normalY, 0.f);
    g.vertices.push_back(makeVertex({ 0.f, y, 0.f }, n, { 0.5f, 0.5f }));
    for (int j = 0; j <= slices; ++j) {
        const float theta = static_cast<float>(j) / slices * glm::two_pi<float>();
        const glm::vec3 p(0.5f * std::cos(theta), y, 0.5f * std::sin(theta));
        g.vertices.push_back(makeVertex(p, n, { p.x + 0.5f, p.z + 0.5f }));
    }
    for (int j = 0; j < slices; ++j) {
        g.indices.insert(g.indices.end(), { centre, centre + 1 + j, centre + 2 + j });
    }
}

// Radius 0.5, height 1. topRadius 0 gives a cone.
Geometry makeCylinder(int slices, float topRadius = 0.5f)
{
    Geometry g;
    const float slope = 0.5f - topRadius;
    for (int j = 0; j <= slices; ++j) {
        const float u = static_cast<float>(j) / slices;
        const float theta = u * glm::two_pi<float>();
        const glm::vec3 radial(std::cos(theta), 0.f, std::sin(theta));
        const glm::vec3 n = glm::normalize(radial + glm::vec3(0.f, slope, 0.f));
        g.vertices.push_back(makeVertex(radial * 0.5f + glm::vec3(0.f, -0.5f, 0.f), n, { u, 1.f }));
        g.vertices.push_back(makeVertex(radial * topRadius + glm::vec3(0.f, 0.5f, 0.f), n, { u, 0.f }));
    }
    for (int j = 0; j < slices; ++j) {
        const uint32_t a = j * 2;
        g.indices.insert(g.indices.end(), { a, a + 1, a + 2, a + 1, a + 3, a + 2 });
    }
    addDisk(g, -0.5f, -1.f, slices);
    if (topRadius > 0.f) {
        addDisk(g, 0.5f, 1.f, slices);
    }
    return g;
}

MaterialParams material(glm::vec3 color, float metallic, float roughness)
{
    MaterialParams p;
    p.baseColor = glm::vec4(color, 1.f);
    p.metallic = metallic;
    p.roughness = roughness;
    return p;
}

glm::vec3 hueColor(float h)
{
    const glm::vec3 k(1.f, 2.f / 3.f, 1.f / 3.f);
    const glm::vec3 p = glm::abs(glm::fract(glm::vec3(h) + k) * 6.f - 3.f);
    return glm::mix(glm::vec3(1.f), glm::clamp(p - 1.f, 0.f, 1.f), 0.75f);
}

// Assembles a LoadedGLTF by hand so procedural scenes go through the same
// draw path as loaded files.
class SceneBuilder {
public:
    SceneBuilder(VulkanEngine& engine, size_t maxMaterials)
        : _engine(engine)
        , _maxMaterials(maxMaterials)
    {
        _file = std::make_shared<LoadedGLTF>();
        _file->creator = &engine;

        std::vector<DescriptorAllocatorGrowable::PoolSizeRatio> sizes = { { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3 },
            { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 3 },
            { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 } };
        _file->descriptorPool.init(engine._device, static_cast<uint32_t>(maxMaterials), sizes);
        _file->materialDataBuffer = engine.create_buffer(sizeof(GLTFMetallic_Roughness::MaterialConstants) * maxMaterials,
            VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VMA_MEMORY_USAGE_CPU_TO_GPU);
    }

    using MaterialRef = std::shared_ptr<GLTFMaterial>;
    using MeshRef = std::shared_ptr<MeshAsset>;

    MaterialRef addMaterial(MaterialParams params, const AllocatedImage* texture = nullptr, VkSampler sampler = VK_NULL_HANDLE)
    {
        assert(_materialCount < _maxMaterials);
        auto mat = std::make_shared<GLTFMaterial>();

        GLTFMetallic_Roughness::MaterialResources resources;
        resources.colorImage = texture ? *texture : _engine._whiteImage;
        resources.colorSampler = texture ? sampler : _engine._defaultSamplerLinear;
        resources.metalRoughImage = _engine._whiteImage;
        resources.metalRoughSampler = _engine._defaultSamplerLinear;
        resources.dataBuffer = _file->materialDataBuffer.buffer;
        resources.dataBufferOffset = static_cast<uint32_t>(_materialCount * sizeof(GLTFMetallic_Roughness::MaterialConstants));

        GLTFMetallic_Roughness::MaterialConstants constants {};
        constants.colorFactors = params.baseColor;
        constants.metal_rough_factors = glm::vec4(params.metallic, params.roughness, 0.f, 0.f);
        constants.colorTexID = _engine.texCache.AddTexture(resources.colorImage.imageView, resources.colorSampler).Index;
        constants.metalRoughTexID = _engine.texCache.AddTexture(resources.metalRoughImage.imageView, resources.metalRoughSampler).Index;
        auto* all = static_cast<GLTFMetallic_Roughness::MaterialConstants*>(_file->materialDataBuffer.info.pMappedData);
        all[_materialCount] = constants;

        params.colorTexID = constants.colorTexID;
        params.hasColorTexture = texture != nullptr;
        mat->params = params;
        mat->data = _engine.metalRoughMaterial.write_material(_engine._device, MaterialPass::MainColor, resources, _file->descriptorPool);

        _file->materials["material" + std::to_string(_materialCount)] = mat;
        _materialCount++;
        return mat;
    }

    // Uploads geometry; the returned mesh owns its GPU buffers.
    MeshRef addMesh(const std::string& name, Geometry geometry, const MaterialRef& mat)
    {
        auto mesh = std::make_shared<MeshAsset>();
        mesh->name = name;

        GeoSurface surface;
        surface.startIndex = 0;
        surface.count = static_cast<uint32_t>(geometry.indices.size());
        surface.material = mat;
        glm::vec3 lo = geometry.vertices[0].position, hi = lo;
        for (const Vertex& v : geometry.vertices) {
            lo = glm::min(lo, v.position);
            hi = glm::max(hi, v.position);
        }
        surface.bounds.origin = (lo + hi) / 2.f;
        surface.bounds.extents = (hi - lo) / 2.f;
        surface.bounds.sphereRadius = glm::length(surface.bounds.extents);
        mesh->surfaces.push_back(surface);

        mesh->meshBuffers = _engine.uploadMesh(geometry.indices, geometry.vertices);
        _file->meshes[name] = mesh;
        return mesh;
    }

    // Same GPU buffers with another material. Not registered in the file, so the
    // buffers are freed once, through the mesh returned by addMesh.
    MeshRef withMaterial(const MeshRef& mesh, const MaterialRef& mat)
    {
        auto alias = std::make_shared<MeshAsset>(*mesh);
        for (GeoSurface& surface : alias->surfaces) {
            surface.material = mat;
        }
        return alias;
    }

    std::shared_ptr<MeshNode> addNode(const MeshRef& mesh, const glm::mat4& transform)
    {
        auto node = std::make_shared<MeshNode>();
        node->mesh = mesh;
        node->localTransform = transform;
        node->refreshTransform(glm::mat4(1.f));
        _file->topNodes.push_back(node);
        return node;
    }

    // RGBA8 checkerboard, sampled with repeat addressing.
    const AllocatedImage& addCheckerTexture(glm::vec3 a, glm::vec3 b, VkSampler& outSampler)
    {
        const int size = 64;
        std::vector<uint32_t> pixels(size * size);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                const bool odd = ((x / (size / 2)) + (y / (size / 2))) % 2 == 1;
                pixels[y * size + x] = glm::packUnorm4x8(glm::vec4(odd ? a : b, 1.f));
            }
        }
        AllocatedImage image = _engine.create_image(pixels.data(), VkExtent3D { size, size, 1 }, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT);
        const std::string name = "checker" + std::to_string(_file->images.size());
        _file->images[name] = image;

        VkSamplerCreateInfo info { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
        info.magFilter = VK_FILTER_NEAREST;
        info.minFilter = VK_FILTER_NEAREST;
        vkCreateSampler(_engine._device, &info, nullptr, &outSampler);
        _file->samplers.push_back(outSampler);
        return _file->images[name];
    }

    MaterialRef addCheckerMaterial(glm::vec3 a, glm::vec3 b, float roughness)
    {
        VkSampler sampler;
        const AllocatedImage& image = addCheckerTexture(a, b, sampler);
        return addMaterial(material(glm::vec3(1.f), 0.f, roughness), &image, sampler);
    }

    std::shared_ptr<LoadedGLTF> finish() { return _file; }

private:
    VulkanEngine& _engine;
    std::shared_ptr<LoadedGLTF> _file;
    size_t _maxMaterials;
    size_t _materialCount { 0 };
};

glm::mat4 trs(glm::vec3 t, glm::vec3 s, float yawDegrees = 0.f)
{
    return glm::translate(t) * glm::rotate(glm::radians(yawDegrees), glm::vec3(0.f, 1.f, 0.f)) * glm::scale(s);
}

SceneLight sun(glm::vec3 direction, float intensity)
{
    SceneLight light;
    light.type = SceneLight::Type::Directional;
    light.direction = glm::normalize(direction);
    light.color = glm::vec3(1.f, 0.96f, 0.9f);
    light.intensity = intensity;
    light.radius = 0.03f;
    return light;
}

SceneLight pointLight(glm::vec3 position, glm::vec3 color, float intensity, float radius)
{
    SceneLight light;
    light.type = SceneLight::Type::Point;
    light.position = position;
    light.color = color;
    light.intensity = intensity;
    light.radius = radius;
    return light;
}

std::vector<SceneBuilder::MaterialRef> addPalette(SceneBuilder& b, int count)
{
    std::vector<SceneBuilder::MaterialRef> palette;
    for (int i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) / count;
        const bool metal = i % 4 == 1;
        const float roughness = i % 4 == 2 ? 0.08f : (i % 4 == 1 ? 0.15f : 0.6f);
        palette.push_back(b.addMaterial(material(hueColor(t), metal ? 1.f : 0.f, roughness)));
    }
    return palette;
}

// Closed box with diffuse, mirror and glass objects: shadows, reflection, refraction.
Scene makeCornell(VulkanEngine& engine)
{
    SceneBuilder b(engine, 16);
    auto white = b.addMaterial(material({ 0.73f, 0.73f, 0.73f }, 0.f, 0.9f));
    auto red = b.addMaterial(material({ 0.65f, 0.05f, 0.05f }, 0.f, 0.9f));
    auto green = b.addMaterial(material({ 0.12f, 0.45f, 0.15f }, 0.f, 0.9f));
    auto blue = b.addMaterial(material({ 0.15f, 0.25f, 0.7f }, 0.f, 0.6f));
    auto mirror = b.addMaterial(material({ 0.95f, 0.95f, 0.95f }, 1.f, 0.02f));
    MaterialParams glassParams = material({ 1.f, 1.f, 1.f }, 0.f, 0.f);
    glassParams.transmission = 1.f;
    glassParams.ior = 1.5f;
    auto glass = b.addMaterial(glassParams);
    MaterialParams panelParams = material({ 1.f, 1.f, 1.f }, 0.f, 1.f);
    panelParams.emissive = glm::vec3(4.f);
    auto panel = b.addMaterial(panelParams);

    auto plane = b.addMesh("plane", makePlane(1.f), white);
    auto cube = b.addMesh("cube", makeCube(), white);
    auto sphere = b.addMesh("sphere", makeSphere(64, 32), mirror);

    const float s = 10.f;
    const glm::mat4 size = glm::scale(glm::vec3(s));
    const glm::vec3 xAxis(1.f, 0.f, 0.f), zAxis(0.f, 0.f, 1.f);
    b.addNode(plane, size);
    b.addNode(plane, glm::translate(glm::vec3(0.f, s, 0.f)) * glm::rotate(glm::pi<float>(), xAxis) * size);
    b.addNode(plane, glm::translate(glm::vec3(0.f, s / 2, -s / 2)) * glm::rotate(glm::half_pi<float>(), xAxis) * size);
    b.addNode(b.withMaterial(plane, red), glm::translate(glm::vec3(-s / 2, s / 2, 0.f)) * glm::rotate(-glm::half_pi<float>(), zAxis) * size);
    b.addNode(b.withMaterial(plane, green), glm::translate(glm::vec3(s / 2, s / 2, 0.f)) * glm::rotate(glm::half_pi<float>(), zAxis) * size);
    b.addNode(b.withMaterial(plane, panel), glm::translate(glm::vec3(0.f, s - 0.01f, 0.f)) * glm::rotate(glm::pi<float>(), xAxis) * glm::scale(glm::vec3(2.5f)));

    b.addNode(b.withMaterial(cube, blue), trs({ -2.2f, 3.f, -1.8f }, { 2.8f, 6.f, 2.8f }, 20.f));
    b.addNode(sphere, trs({ 2.3f, 1.6f, -1.f }, glm::vec3(3.2f)));
    b.addNode(b.withMaterial(sphere, glass), trs({ 0.2f, 1.3f, 2.4f }, glm::vec3(2.6f)));

    Scene scene;
    scene.items.push_back({ b.finish() });
    SceneLight lamp = pointLight({ 0.f, 9.8f, 0.f }, glm::vec3(1.f, 0.95f, 0.85f), 330.f, 0.7f);
    lamp.type = SceneLight::Type::Spot;
    lamp.direction = { 0.f, -1.f, 0.f };
    lamp.innerAngle = 1.0f;
    lamp.outerAngle = 1.35f;
    scene.lights.push_back(lamp);
    scene.cameraPosition = { 0.f, 5.f, 13.f };
    scene.cameraSpeed = 6.f;
    return scene;
}

// One of every primitive plus a loaded model on a textured floor, three light types.
Scene makeShapes(VulkanEngine& engine)
{
    SceneBuilder b(engine, 16);
    auto floorMat = b.addCheckerMaterial({ 0.85f, 0.85f, 0.85f }, { 0.25f, 0.25f, 0.28f }, 0.35f);
    auto plastic = b.addMaterial(material({ 0.8f, 0.15f, 0.12f }, 0.f, 0.35f));
    auto gold = b.addMaterial(material({ 1.f, 0.77f, 0.34f }, 1.f, 0.2f));
    auto chrome = b.addMaterial(material({ 0.95f, 0.95f, 0.95f }, 1.f, 0.03f));
    auto matte = b.addMaterial(material({ 0.2f, 0.5f, 0.85f }, 0.f, 0.9f));
    MaterialParams glassParams = material({ 0.9f, 1.f, 0.95f }, 0.f, 0.f);
    glassParams.transmission = 1.f;
    auto glass = b.addMaterial(glassParams);

    b.addNode(b.addMesh("floor", makePlane(15.f), floorMat), glm::scale(glm::vec3(30.f)));
    b.addNode(b.addMesh("cube", makeCube(), plastic), trs({ -4.5f, 0.75f, 0.f }, glm::vec3(1.5f), 30.f));
    auto sphere = b.addMesh("sphere", makeSphere(64, 32), chrome);
    b.addNode(sphere, trs({ -1.5f, 0.9f, 0.f }, glm::vec3(1.8f)));
    b.addNode(b.addMesh("cylinder", makeCylinder(48), gold), trs({ 1.5f, 1.f, 0.f }, { 1.4f, 2.f, 1.4f }));
    b.addNode(b.addMesh("cone", makeCylinder(48, 0.f), matte), trs({ 4.5f, 1.f, 0.f }, { 1.6f, 2.f, 1.6f }));
    b.addNode(b.withMaterial(sphere, glass), trs({ 0.f, 0.7f, 2.8f }, glm::vec3(1.4f)));

    Scene scene;
    scene.items.push_back({ b.finish() });
    // Loaded model next to the procedural ones: keep only Suzanne from the file.
    const std::string modelPath = "../assets/basicmesh.glb";
    if (std::filesystem::exists(modelPath)) {
        if (auto models = loadGltf(&engine, modelPath)) {
            std::erase_if((*models)->topNodes, [](const std::shared_ptr<Node>& node) {
                auto* meshNode = dynamic_cast<MeshNode*>(node.get());
                return !meshNode || meshNode->mesh->name != "Suzanne";
            });
            scene.items.push_back({ *models, trs({ 0.f, 1.6f, -3.5f }, glm::vec3(1.5f)) });
        }
    }

    scene.lights.push_back(sun({ -0.4f, -1.f, -0.35f }, 2.2f));
    scene.lights.push_back(pointLight({ -5.f, 3.5f, 4.f }, { 0.4f, 0.6f, 1.f }, 45.f, 0.3f));
    SceneLight spot = pointLight({ 5.f, 6.f, 4.f }, { 1.f, 0.85f, 0.6f }, 220.f, 0.25f);
    spot.type = SceneLight::Type::Spot;
    spot.direction = glm::normalize(glm::vec3(1.5f, 0.f, 0.f) - spot.position);
    spot.innerAngle = 0.25f;
    spot.outerAngle = 0.42f;
    scene.lights.push_back(spot);

    scene.cameraPosition = { 0.f, 2.8f, 8.f };
    scene.cameraPitch = -0.22f;
    scene.cameraSpeed = 6.f;
    return scene;
}

// count objects that share two meshes: tests instancing in the TLAS.
Scene makeGrid(VulkanEngine& engine, int count)
{
    count = count > 0 ? count : 1024;
    const int side = static_cast<int>(std::ceil(std::sqrt(static_cast<float>(count))));
    const float spacing = 1.6f;
    const float extent = side * spacing;

    SceneBuilder b(engine, 40);
    auto floorMat = b.addCheckerMaterial({ 0.8f, 0.8f, 0.8f }, { 0.35f, 0.35f, 0.38f }, 0.5f);
    auto palette = addPalette(b, 16);

    b.addNode(b.addMesh("floor", makePlane(side / 2.f), floorMat), glm::scale(glm::vec3(extent + 8.f)));
    auto sphere = b.addMesh("sphere", makeSphere(32, 16), palette[0]);
    auto cube = b.addMesh("cube", makeCube(), palette[0]);

    std::vector<SceneBuilder::MeshRef> variants;
    for (auto& mat : palette) {
        variants.push_back(b.withMaterial(sphere, mat));
        variants.push_back(b.withMaterial(cube, mat));
    }

    for (int i = 0; i < count; ++i) {
        const int x = i % side, z = i / side;
        const glm::vec3 p((x - (side - 1) / 2.f) * spacing, 0.5f, (z - (side - 1) / 2.f) * spacing);
        const size_t variant = (static_cast<size_t>(x) * 7 + static_cast<size_t>(z) * 13) % variants.size();
        b.addNode(variants[variant], trs(p, glm::vec3(1.f), static_cast<float>((x * 37 + z * 11) % 90)));
    }

    Scene scene;
    scene.items.push_back({ b.finish() });
    scene.lights.push_back(sun({ -0.5f, -1.f, -0.3f }, 2.5f));
    const float lampHeight = extent * 0.35f + 3.f;
    scene.lights.push_back(pointLight({ 0.f, lampHeight, 0.f }, { 1.f, 0.9f, 0.8f }, 2.5f * lampHeight * lampHeight, 0.5f));
    // Large grids are viewed from inside, so objects stay bigger than a pixel.
    const float view = std::min(extent, 60.f);
    scene.cameraPosition = { 0.f, view * 0.45f + 2.f, view * 0.75f + 4.f };
    scene.cameraPitch = -0.55f;
    scene.cameraSpeed = std::max(6.f, view * 0.6f);
    return scene;
}

// count objects that each have their own mesh: tests many bottom-level structures.
Scene makeUnique(VulkanEngine& engine, int count)
{
    count = count > 0 ? count : 256;
    const int side = static_cast<int>(std::ceil(std::sqrt(static_cast<float>(count))));
    const float spacing = 1.6f;
    const float extent = side * spacing;

    SceneBuilder b(engine, 40);
    auto floorMat = b.addCheckerMaterial({ 0.8f, 0.8f, 0.8f }, { 0.35f, 0.35f, 0.38f }, 0.5f);
    auto palette = addPalette(b, 16);
    b.addNode(b.addMesh("floor", makePlane(side / 2.f), floorMat), glm::scale(glm::vec3(extent + 8.f)));

    for (int i = 0; i < count; ++i) {
        const int x = i % side, z = i / side;
        const glm::vec3 p((x - (side - 1) / 2.f) * spacing, 0.65f, (z - (side - 1) / 2.f) * spacing);
        auto mesh = b.addMesh("blob" + std::to_string(i), makeSphere(48, 24, static_cast<uint32_t>(i + 1)), palette[i % palette.size()]);
        b.addNode(mesh, trs(p, glm::vec3(1.2f)));
    }

    Scene scene;
    scene.items.push_back({ b.finish() });
    scene.lights.push_back(sun({ -0.5f, -1.f, -0.3f }, 2.5f));
    scene.cameraPosition = { 0.f, extent * 0.45f + 2.f, extent * 0.75f + 4.f };
    scene.cameraPitch = -0.55f;
    scene.cameraSpeed = std::max(6.f, extent * 0.6f);
    return scene;
}

// count coloured point lights among pillars: tests many lights and their shadows.
Scene makeLights(VulkanEngine& engine, int count)
{
    count = count > 0 ? count : 16;

    SceneBuilder b(engine, 8);
    auto floorMat = b.addMaterial(material({ 0.8f, 0.8f, 0.8f }, 0.f, 0.7f));
    auto pillarMat = b.addMaterial(material({ 0.7f, 0.7f, 0.72f }, 0.f, 0.5f));
    auto chrome = b.addMaterial(material({ 0.95f, 0.95f, 0.95f }, 1.f, 0.05f));

    b.addNode(b.addMesh("floor", makePlane(1.f), floorMat), glm::scale(glm::vec3(40.f)));
    auto pillar = b.addMesh("pillar", makeCylinder(32), pillarMat);
    for (int x = -2; x <= 2; ++x) {
        for (int z = -2; z <= 2; ++z) {
            if (x == 0 && z == 0) {
                continue;
            }
            b.addNode(pillar, trs({ x * 4.f, 2.f, z * 4.f }, { 0.8f, 4.f, 0.8f }));
        }
    }
    b.addNode(b.addMesh("sphere", makeSphere(64, 32), chrome), trs({ 0.f, 1.5f, 0.f }, glm::vec3(3.f)));

    Scene scene;
    scene.items.push_back({ b.finish() });
    for (int i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) / count;
        const float angle = t * glm::two_pi<float>() * 3.f;
        const float radius = 3.f + 11.f * t;
        const glm::vec3 p(std::cos(angle) * radius, 2.5f, std::sin(angle) * radius);
        scene.lights.push_back(pointLight(p, hueColor(t), 160.f / std::sqrt(static_cast<float>(count)), 0.25f));
    }
    scene.cameraPosition = { 0.f, 9.f, 22.f };
    scene.cameraPitch = -0.38f;
    scene.cameraSpeed = 9.f;
    return scene;
}

// Objects orbiting a mirror sphere: the transforms change every frame.
Scene makeAnimated(VulkanEngine& engine, int count)
{
    count = count > 0 ? count : 24;

    SceneBuilder b(engine, 40);
    auto floorMat = b.addCheckerMaterial({ 0.8f, 0.8f, 0.8f }, { 0.3f, 0.3f, 0.33f }, 0.4f);
    auto chrome = b.addMaterial(material({ 0.95f, 0.95f, 0.95f }, 1.f, 0.03f));
    auto palette = addPalette(b, 12);

    b.addNode(b.addMesh("floor", makePlane(10.f), floorMat), glm::scale(glm::vec3(30.f)));
    auto sphere = b.addMesh("sphere", makeSphere(48, 24), chrome);
    auto cube = b.addMesh("cube", makeCube(), chrome);
    b.addNode(sphere, trs({ 0.f, 2.f, 0.f }, glm::vec3(3.f)));

    std::vector<std::shared_ptr<MeshNode>> movers;
    for (int i = 0; i < count; ++i) {
        auto mesh = b.withMaterial(i % 2 ? cube : sphere, palette[i % palette.size()]);
        movers.push_back(b.addNode(mesh, glm::mat4(1.f)));
    }

    Scene scene;
    scene.items.push_back({ b.finish() });
    scene.lights.push_back(sun({ -0.4f, -1.f, -0.3f }, 2.f));
    scene.lights.push_back(pointLight({ 0.f, 6.f, 0.f }, { 1.f, 0.85f, 0.7f }, 120.f, 0.3f));
    scene.cameraPosition = { 0.f, 4.5f, 13.f };
    scene.cameraPitch = -0.25f;
    scene.cameraSpeed = 6.f;

    scene.animate = [movers](Scene& s, float seconds) {
        const int n = static_cast<int>(movers.size());
        for (int i = 0; i < n; ++i) {
            const float t = static_cast<float>(i) / n;
            const float ring = 3.5f + 2.5f * (i % 3);
            const float angle = t * glm::two_pi<float>() + seconds * (0.9f - 0.2f * (i % 3));
            const float height = 1.f + 0.8f * std::sin(seconds * 1.7f + t * 20.f) + 0.6f * (i % 3);
            movers[i]->localTransform = trs({ std::cos(angle) * ring, height, std::sin(angle) * ring }, glm::vec3(0.8f), glm::degrees(seconds + t * 6.f));
            movers[i]->refreshTransform(glm::mat4(1.f));
        }
        if (s.lights.size() > 1) {
            s.lights[1].position = { 5.f * std::cos(seconds * 0.6f), 6.f, 5.f * std::sin(seconds * 0.6f) };
        }
    };
    scene.animate(scene, 0.f);
    return scene;
}

// Places the camera in front of the scene's bounding box so the whole model is in view.
void frameCamera(Scene& scene)
{
    DrawContext objects;
    for (auto& item : scene.items) {
        item.content->Draw(item.transform, objects);
    }
    glm::vec3 lo(FLT_MAX), hi(-FLT_MAX);
    auto grow = [&](const std::vector<RenderObject>& list) {
        for (const RenderObject& r : list) {
            for (int corner = 0; corner < 8; ++corner) {
                const glm::vec3 sign((corner & 1) ? 1.f : -1.f, (corner & 2) ? 1.f : -1.f, (corner & 4) ? 1.f : -1.f);
                const glm::vec3 p = glm::vec3(r.transform * glm::vec4(r.bounds.origin + sign * r.bounds.extents, 1.f));
                lo = glm::min(lo, p);
                hi = glm::max(hi, p);
            }
        }
    };
    grow(objects.OpaqueSurfaces);
    grow(objects.TransparentSurfaces);
    if (lo.x > hi.x) {
        return;
    }
    const glm::vec3 centre = (lo + hi) * 0.5f;
    const float radius = glm::length(hi - lo) * 0.5f;
    scene.cameraPitch = -0.3f;
    scene.cameraPosition = centre + glm::vec3(0.f, std::sin(0.3f), std::cos(0.3f)) * radius * 1.25f;
    scene.cameraSpeed = std::max(1.2f, radius * 0.6f);
}

Scene makeFromFile(VulkanEngine& engine, const std::string& path)
{
    Scene scene;
    auto file = loadGltf(&engine, path);
    if (file.has_value()) {
        scene.items.push_back({ *file });
    } else {
        fmt::println("Scene file {} could not be loaded", path);
    }
    scene.lights.push_back(sun({ -0.35f, -1.f, -0.5f }, 3.f));
    frameCamera(scene);
    return scene;
}

} // namespace

// Not part of the repository: see tests/fetch_assets.py.
const char* const kSponzaPath = "../assets/sponza/Sponza.gltf";

std::vector<std::string> sceneNames()
{
    std::vector<std::string> names { "structure", "cornell", "shapes", "grid", "unique", "lights", "animated", "empty" };
    if (std::filesystem::exists(kSponzaPath)) {
        names.insert(names.begin() + 1, "sponza");
    }
    return names;
}

Scene makeScene(VulkanEngine& engine, const std::string& name, int size)
{
    Scene scene;
    if (name == "cornell") {
        scene = makeCornell(engine);
    } else if (name == "shapes") {
        scene = makeShapes(engine);
    } else if (name == "grid") {
        scene = makeGrid(engine, size);
    } else if (name == "unique") {
        scene = makeUnique(engine, size);
    } else if (name == "lights") {
        scene = makeLights(engine, size);
    } else if (name == "animated") {
        scene = makeAnimated(engine, size);
    } else if (name == "empty") {
        scene.lights.push_back(sun({ -0.4f, -1.f, -0.3f }, 2.f));
    } else if (name == "sponza") {
        // Courtyard open to the sky: the sun comes in through the roof opening.
        scene = makeFromFile(engine, kSponzaPath);
        scene.lights.clear();
        scene.lights.push_back(sun({ -0.5f, -1.f, -0.16f }, 7.f));
        scene.cameraPosition = { -9.5f, 1.7f, -0.4f };
        scene.cameraPitch = 0.08f;
        scene.cameraYaw = glm::half_pi<float>();
        scene.cameraSpeed = 3.f;
    } else if (name.rfind("gltf:", 0) == 0) {
        scene = makeFromFile(engine, name.substr(5));
    } else {
        // Indoor model: lamps along the hall, since sunlight does not reach inside.
        scene = makeFromFile(engine, "../assets/structure.glb");
        scene.cameraPosition = { 30.f, 0.f, -85.f };
        for (int i = 0; i < 4; ++i) {
            scene.lights.push_back(pointLight({ 30.f, 4.f, -78.f - 40.f * i }, { 1.f, 0.9f, 0.75f }, 320.f, 1.f));
        }
    }
    scene.name = name;
    return scene;
}
