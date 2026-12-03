#include "Cone.h"
#include <algorithm>
#include <cmath>

namespace {

constexpr float PI = 3.14159265358979323846f;

void addTriangle(std::vector<ShapeVertex>& data, const ShapeVertex& a, const ShapeVertex& b, const ShapeVertex& c) {
    data.push_back(a);
    data.push_back(b);
    data.push_back(c);
}

// Curved slope: radius decreases with height
ShapeVertex slopeVertex(float theta, float y) {
    float radius = 0.5f * (0.5f - y);
    float x = radius * std::cos(theta);
    float z = radius * std::sin(theta);

    glm::vec3 position(x, y, z);
    glm::vec3 normal = glm::normalize(glm::vec3(std::cos(theta), 0.5f, std::sin(theta)));
    glm::vec2 uv(1.f - theta / (2.f * PI), y + 0.5f);

    return {position, normal, uv};
}

// Bottom cap: constant downward normal
ShapeVertex capVertex(float theta, float radius) {
    float x = radius * std::cos(theta);
    float z = radius * std::sin(theta);

    return {glm::vec3(x, -0.5f, z), glm::vec3(0.f, -1.f, 0.f), glm::vec2(x + 0.5f, z + 0.5f)};
}

}

std::vector<ShapeVertex> Cone::generateShape(int param1, int param2) {
    int stacks = std::max(1, param1);
    int slices = std::max(3, param2);

    std::vector<ShapeVertex> data;

    for (int i = 0; i < slices; i++) {
        float t0 = 2.f * PI * i / slices;
        float t1 = 2.f * PI * (i + 1) / slices;

        // Slope tiles
        for (int j = 0; j < stacks; j++) {
            float y0 = -0.5f + static_cast<float>(j) / stacks;
            float y1 = -0.5f + static_cast<float>(j + 1) / stacks;

            ShapeVertex a = slopeVertex(t0, y0);
            ShapeVertex b = slopeVertex(t1, y0);
            ShapeVertex c = slopeVertex(t0, y1);
            ShapeVertex d = slopeVertex(t1, y1);

            // Tip normal points toward the middle of its wedge
            if (j == stacks - 1) {
                float middle = (t0 + t1) * 0.5f;
                glm::vec3 tipNormal = glm::normalize(glm::vec3(std::cos(middle), 0.5f, std::sin(middle)));
                c.normal = tipNormal;
                d.normal = tipNormal;
            }

            addTriangle(data, a, c, b);
            if (j < stacks - 1) addTriangle(data, b, c, d);
        }

        // Bottom cap: concentric radial tiles
        for (int j = 0; j < stacks; j++) {
            float r0 = 0.5f * j / stacks;
            float r1 = 0.5f * (j + 1) / stacks;

            ShapeVertex a = capVertex(t0, r0);
            ShapeVertex b = capVertex(t1, r0);
            ShapeVertex c = capVertex(t0, r1);
            ShapeVertex d = capVertex(t1, r1);

            if (j == 0) {
                addTriangle(data, a, c, d);
            } else {
                addTriangle(data, a, d, b);
                addTriangle(data, a, c, d);
            }
        }
    }

    return data;
}