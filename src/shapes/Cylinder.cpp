#include "Cylinder.h"
#include <algorithm>
#include <cmath>

namespace {

constexpr float PI = 3.14159265358979323846f;

// Add one triangle (3 vertices)
void addTriangle(std::vector<ShapeVertex>& data, const ShapeVertex& a, const ShapeVertex& b, const ShapeVertex& c) {
    data.push_back(a);
    data.push_back(b);
    data.push_back(c);
}

// Position, normal, UV on curved cylinder surface
ShapeVertex sideVertex(float theta, float y) {
    float x = 0.5f * std::cos(theta);
    float z = 0.5f * std::sin(theta);

    glm::vec3 position(x, y, z);
    glm::vec3 normal(std::cos(theta), 0.f, std::sin(theta));
    glm::vec2 uv(1.f - theta / (2.f * PI), y + 0.5f);

    return {position, normal, uv};
}

// Position, normal, UV on flat cylinder cap
ShapeVertex capVertex(float theta, float radius, float y) {
    float x = radius * std::cos(theta);
    float z = radius * std::sin(theta);

    glm::vec3 position(x, y, z);
    glm::vec3 normal(0.f, y > 0.f ? 1.f : -1.f, 0.f);
    glm::vec2 uv(x + 0.5f, z + 0.5f);

    return {position, normal, uv};
}

}

std::vector<ShapeVertex> Cylinder::generateShape(int param1, int param2) {
    // Minimum tessellation
    int stacks = std::max(1, param1);
    int slices = std::max(3, param2);

    std::vector<ShapeVertex> data;

    for (int i = 0; i < slices; i++) {
        float t0 = 2.f * PI * i / slices;
        float t1 = 2.f * PI * (i + 1) / slices;

        // Side: each quad becomes 2 triangles
        for (int j = 0; j < stacks; j++) {
            float y0 = -0.5f + static_cast<float>(j) / stacks;
            float y1 = -0.5f + static_cast<float>(j + 1) / stacks;

            ShapeVertex a = sideVertex(t0, y0);
            ShapeVertex b = sideVertex(t1, y0);
            ShapeVertex c = sideVertex(t0, y1);
            ShapeVertex d = sideVertex(t1, y1);

            addTriangle(data, a, c, b);
            addTriangle(data, b, c, d);
        }

        // Top and bottom caps
        for (int cap = 0; cap < 2; cap++) {
            float y = cap == 0 ? 0.5f : -0.5f;
            bool top = cap == 0;

            // Radial rings controlled by param1
            for (int j = 0; j < stacks; j++) {
                float r0 = 0.5f * j / stacks;
                float r1 = 0.5f * (j + 1) / stacks;

                ShapeVertex a = capVertex(t0, r0, y);
                ShapeVertex b = capVertex(t1, r0, y);
                ShapeVertex c = capVertex(t0, r1, y);
                ShapeVertex d = capVertex(t1, r1, y);

                // Center fan
                if (j == 0) {
                    if (top) addTriangle(data, a, d, c);
                    else addTriangle(data, a, c, d);
                }
                // Outer rings
                else {
                    if (top) {
                        addTriangle(data, a, b, d);
                        addTriangle(data, a, d, c);
                    } else {
                        addTriangle(data, a, d, b);
                        addTriangle(data, a, c, d);
                    }
                }
            }
        }
    }

    return data;
}