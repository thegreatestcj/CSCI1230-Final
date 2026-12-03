#pragma once

#include <glm/glm.hpp>
#include "utils/scenedata.h"

class RealtimeCamera {
public:
    void setData(const SceneCameraData& data);

    glm::mat4 getViewMatrix() const;
    glm::mat4 getProjectionMatrix(float aspect, float nearPlane, float farPlane) const;


    glm::vec3 getPosition() const { return m_pos; }

    // Camera directions
    glm::vec3 getLook() const { return m_look; }
    glm::vec3 getRight() const { return glm::normalize(glm::cross(m_look, m_up)); }

    // Camera movement
    void translate(const glm::vec3& displacement);
    void rotate(float deltaX, float deltaY);

private:
    glm::vec3 m_pos = glm::vec3(0.f, 0.f, 2.5f);
    glm::vec3 m_look = glm::vec3(0.f, 0.f, -1.f);
    glm::vec3 m_up = glm::vec3(0.f, 1.f, 0.f);

    float m_heightAngle = 1.04719755f;
};