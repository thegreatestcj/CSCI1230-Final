#include "Sphere.h"
#include <algorithm>
#include <cmath>

namespace {

constexpr float PI = 3.14159265358979323846f;

// Spherical coordinates -> position, outward normal, UV
ShapeVertex sphereVertex(float phi, float theta) {
    float x = 0.5f * std::sin(phi) * std::cos(theta);
    float y = 0.5f * std::cos(phi);
    float z = -0.5f * std::sin(phi) * std::sin(theta);

    glm::vec3 position(x, y, z);
    glm::vec3 normal = glm::normalize(position);
    glm::vec2 uv(theta / (2.f * PI), 1.f - phi / PI);

    return {position, normal, uv};
}

void addTriangle(std::vector<ShapeVertex>& data, const ShapeVertex& a, const ShapeVertex& b, const ShapeVertex& c) {
    data.push_back(a);
    data.push_back(b);
    data.push_back(c);
}

}

std::vector<ShapeVertex> Sphere::generateShape(int param1, int param2) {
    int stacks = std::max(2, param1);
    int slices = std::max(3, param2);

    std::vector<ShapeVertex> data;
    data.reserve(6 * slices * (stacks - 1));

    for (int i = 0; i < stacks; i++) {
        float phi0 = PI * i / stacks;
        float phi1 = PI * (i + 1) / stacks;

        for (int j = 0; j < slices; j++) {
            float theta0 = 2.f * PI * j / slices;
            float theta1 = 2.f * PI * (j + 1) / slices;

            ShapeVertex a = sphereVertex(phi0, theta0);
            ShapeVertex b = sphereVertex(phi1, theta0);
            ShapeVertex c = sphereVertex(phi1, theta1);
            ShapeVertex d = sphereVertex(phi0, theta1);

            // Avoid degenerate triangles at the poles
            if (i < stacks - 1) addTriangle(data, a, b, c);
            if (i > 0) addTriangle(data, a, c, d);
        }
    }

    return data;
}