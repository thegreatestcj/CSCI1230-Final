#include "SDL_events.h"
#include <vk_types.h>

class Camera {
public:
    glm::vec3 position { 0.f };
    // vertical rotation
    float pitch { 0.f };
    // horizontal rotation
    float yaw { 0.f };
    // world units per second
    float speed { 30.f };
    float sprintFactor { 4.f };
    // radians per pixel of mouse travel
    float lookSensitivity { 0.005f };

    glm::mat4 getViewMatrix() const;
    glm::mat4 getRotationMatrix() const;

    // New presses are ignored while the UI wants the keyboard or the mouse;
    // releases always count, so no key stays held.
    void processSDLEvent(const SDL_Event& e, bool uiWantsKeyboard = false, bool uiWantsMouse = false);
    void releaseAll();

    void update(float deltaSeconds);

private:
    bool _forward { false };
    bool _back { false };
    bool _left { false };
    bool _right { false };
    bool _up { false };
    bool _down { false };
    bool _sprint { false };
    bool _looking { false };
};
