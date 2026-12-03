#include "RealtimeCamera.h"
#include <algorithm>
#include <cmath>

void RealtimeCamera::setData(const SceneCameraData& data) {
    m_pos = glm::vec3(data.pos);
    m_look = glm::normalize(glm::vec3(data.look));
    m_up = glm::normalize(glm::vec3(data.up));
    m_heightAngle = data.heightAngle;
}

glm::mat4 RealtimeCamera::getViewMatrix() const {
    // Camera basis: w points backward, u right, v upward
    glm::vec3 w = glm::normalize(-m_look);
    glm::vec3 u = glm::normalize(glm::cross(m_up, w));
    glm::vec3 v = glm::cross(w, u);

    // World-to-camera transformation
    glm::mat4 view(1.f);
    view[0] = glm::vec4(u.x, v.x, w.x, 0.f);
    view[1] = glm::vec4(u.y, v.y, w.y, 0.f);
    view[2] = glm::vec4(u.z, v.z, w.z, 0.f);
    view[3] = glm::vec4(-glm::dot(u, m_pos), -glm::dot(v, m_pos), -glm::dot(w, m_pos), 1.f);

    return view;
}

glm::mat4 RealtimeCamera::getProjectionMatrix(float aspect, float nearPlane, float farPlane) const {
    // Perspective projection without glm::perspective()
    float n = std::max(0.01f, nearPlane);
    float f = std::max(n + 0.01f, farPlane);
    float a = std::max(0.01f, aspect);
    float scale = 1.f / std::tan(m_heightAngle * 0.5f);

    glm::mat4 projection(0.f);
    projection[0][0] = scale / a;
    projection[1][1] = scale;
    projection[2][2] = -(f + n) / (f - n);
    projection[2][3] = -1.f;
    projection[3][2] = -(2.f * f * n) / (f - n);

    return projection;

}

namespace {

// rotate a vector around an axis
glm::vec3 rotateVector(const glm::vec3& v, const glm::vec3& axis, float angle) {
    glm::vec3 a = glm::normalize(axis);
    float c = std::cos(angle);
    float s = std::sin(angle);

    return v * c + glm::cross(a, v) * s + a * glm::dot(a, v) * (1.f - c);
}

}

// Translate camera in world space
void RealtimeCamera::translate(const glm::vec3& displacement) {
    m_pos += displacement;
}

// Rotate camera using mouse displacement
void RealtimeCamera::rotate(float deltaX, float deltaY) {
    const float sensitivity = 0.003f;
    const glm::vec3 worldUp(0.f, 1.f, 0.f);

    // Horizontal movement: yaw around world Y
    float yaw = -deltaX * sensitivity;
    m_look = glm::normalize(rotateVector(m_look, worldUp, yaw));
    m_up = glm::normalize(rotateVector(m_up, worldUp, yaw));

    // Vertical movement: pitch around camera right
    glm::vec3 right = glm::normalize(glm::cross(m_look, m_up));
    float currentPitch = std::asin(std::clamp(glm::dot(m_look, worldUp), -1.f, 1.f));
    float pitch = std::clamp(-deltaY * sensitivity, -1.55334f - currentPitch, 1.55334f - currentPitch);

    m_look = glm::normalize(rotateVector(m_look, right, pitch));
    m_up = glm::normalize(glm::cross(right, m_look));
}