#include "Cube.h"
#include <algorithm>

namespace {

// Vertex on a cube face, with flat normal and UV
ShapeVertex faceVertex(const glm::vec3& center, const glm::vec3& uAxis, const glm::vec3& vAxis, const glm::vec3& normal, float u, float v) {
    glm::vec3 position = center + (u - 0.5f) * uAxis + (v - 0.5f) * vAxis;
    return {position, normal, glm::vec2(u, v)};
}

// Divide one face into tiles, then triangles
void makeFace(std::vector<ShapeVertex>& data, const glm::vec3& center, const glm::vec3& uAxis, const glm::vec3& vAxis, int divisions) {
    glm::vec3 normal = glm::normalize(glm::cross(uAxis, vAxis));

    for (int i = 0; i < divisions; i++) {
        for (int j = 0; j < divisions; j++) {
            float u0 = static_cast<float>(i) / divisions;
            float u1 = static_cast<float>(i + 1) / divisions;
            float v0 = static_cast<float>(j) / divisions;
            float v1 = static_cast<float>(j + 1) / divisions;

            ShapeVertex a = faceVertex(center, uAxis, vAxis, normal, u0, v0);
            ShapeVertex b = faceVertex(center, uAxis, vAxis, normal, u1, v0);
            ShapeVertex c = faceVertex(center, uAxis, vAxis, normal, u1, v1);
            ShapeVertex d = faceVertex(center, uAxis, vAxis, normal, u0, v1);

            data.insert(data.end(), {a, b, c, a, c, d});
        }
    }
}

}

std::vector<ShapeVertex> Cube::generateShape(int param1, int param2) {
    int divisions = std::max(1, param1);
    std::vector<ShapeVertex> data;
    data.reserve(36 * divisions * divisions);

    // Six faces: each pair of axes determines outward normal
    makeFace(data, glm::vec3(0.f, 0.f, 0.5f), glm::vec3(1.f, 0.f, 0.f), glm::vec3(0.f, 1.f, 0.f), divisions);
    makeFace(data, glm::vec3(0.f, 0.f, -0.5f), glm::vec3(-1.f, 0.f, 0.f), glm::vec3(0.f, 1.f, 0.f), divisions);

    makeFace(data, glm::vec3(0.5f, 0.f, 0.f), glm::vec3(0.f, 0.f, -1.f), glm::vec3(0.f, 1.f, 0.f), divisions);
    makeFace(data, glm::vec3(-0.5f, 0.f, 0.f), glm::vec3(0.f, 0.f, 1.f), glm::vec3(0.f, 1.f, 0.f), divisions);

    makeFace(data, glm::vec3(0.f, 0.5f, 0.f), glm::vec3(1.f, 0.f, 0.f), glm::vec3(0.f, 0.f, -1.f), divisions);
    makeFace(data, glm::vec3(0.f, -0.5f, 0.f), glm::vec3(1.f, 0.f, 0.f), glm::vec3(0.f, 0.f, 1.f), divisions);

    return data;
}