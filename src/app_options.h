#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Command line options. With --frames N the app renders N frames, writes the
// requested screenshot and stats file, and exits (used by the test scripts).
struct AppOptions {
    std::string scene { "structure" };
    int sceneSize { 0 };
    std::string secondScene; // loaded halfway through a capture (--then)
    std::string renderer { "deferred" };
    uint32_t width { 1700 };
    uint32_t height { 900 };
    bool validation { false };
    bool hidden { false };
    bool vsync { true };
    int captureFrames { 0 };
    std::string screenshotPath;
    std::string statsPath;
    std::string heldKeys; // --hold: keys held down for the whole capture
    int lookX { 0 }; // --look: one right-button drag, in pixels
    int lookY { 0 };
    std::string recordDir; // --record: every frame is written here, at a fixed 1/60 s step
    bool fixedStep { false }; // --fixed-step: time advances 1/60 s per frame (implied by --record)
    std::vector<float> cameraPose; // --camera: x, y, z, pitch and yaw in degrees
    float cameraSpeed { 0.f }; // --speed: 0 keeps the scene's own
    float turnRate { 0.f }; // --turn: degrees per second to the right
    std::vector<std::pair<std::string, std::string>> rendererOptions; // --set key=value

    static AppOptions parse(int argc, char** argv);
};
