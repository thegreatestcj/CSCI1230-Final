#include "camera.h"
#include "glm/gtx/quaternion.hpp"
#include "glm/gtx/transform.hpp"

glm::mat4 Camera::getViewMatrix() const
{
    // to create a correct model view, we need to move the world in opposite
    // direction to the camera
    //  so we will create the camera model matrix and invert
    glm::mat4 cameraTranslation = glm::translate(glm::mat4(1.f), position);
    glm::mat4 cameraRotation = getRotationMatrix();
    return glm::inverse(cameraTranslation * cameraRotation);
}

glm::mat4 Camera::getRotationMatrix() const
{
    // fairly typical FPS style camera. we join the pitch and yaw rotations into
    // the final rotation matrix

    glm::quat pitchRotation = glm::angleAxis(pitch, glm::vec3 { 1.f, 0.f, 0.f });
    glm::quat yawRotation = glm::angleAxis(yaw, glm::vec3 { 0.f, -1.f, 0.f });

    return glm::toMat4(yawRotation) * glm::toMat4(pitchRotation);
}

void Camera::processSDLEvent(const SDL_Event& e, bool uiWantsKeyboard, bool uiWantsMouse)
{
    if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) {
        const bool down = e.type == SDL_KEYDOWN;
        if (down && uiWantsKeyboard) {
            return;
        }
        switch (e.key.keysym.scancode) {
        case SDL_SCANCODE_W: _forward = down; break;
        case SDL_SCANCODE_S: _back = down; break;
        case SDL_SCANCODE_A: _left = down; break;
        case SDL_SCANCODE_D: _right = down; break;
        case SDL_SCANCODE_E:
        case SDL_SCANCODE_SPACE: _up = down; break;
        case SDL_SCANCODE_Q: _down = down; break;
        case SDL_SCANCODE_LSHIFT:
        case SDL_SCANCODE_RSHIFT: _sprint = down; break;
        default: break;
        }
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT && !uiWantsMouse) {
        _looking = true;
    }
    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_RIGHT) {
        _looking = false;
    }

    if (e.type == SDL_MOUSEMOTION && _looking) {
        yaw += (float)e.motion.xrel * lookSensitivity;
        pitch -= (float)e.motion.yrel * lookSensitivity;
        const float limit = glm::radians(89.f);
        pitch = glm::clamp(pitch, -limit, limit);
    }
}

void Camera::releaseAll()
{
    _forward = _back = _left = _right = _up = _down = _sprint = _looking = false;
}

void Camera::update(float deltaSeconds)
{
    const glm::vec3 local(float(_right) - float(_left), 0.f, float(_back) - float(_forward));
    glm::vec3 move = glm::vec3(getRotationMatrix() * glm::vec4(local, 0.f));
    move.y += float(_up) - float(_down);

    const float length = glm::length(move);
    if (length < 1e-4f) {
        return;
    }
    position += move / length * speed * (_sprint ? sprintFactor : 1.f) * deltaSeconds;
}
