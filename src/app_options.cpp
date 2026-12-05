#include "app_options.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace {

const char* kUsage =
    "Options:\n"
    "  --scene NAME        structure | sponza | cornell | shapes | grid | unique | lights | animated | empty | gltf:<path>\n"
    "  --size N            object or light count of the scene (0 = default)\n"
    "  --then NAME         with --frames: switch to this scene halfway through\n"
    "  --renderer KEY      forward | rt | deferred\n"
    "  --set KEY=VALUE     renderer setting, repeatable (rt: bounces, spp, accumulate, aa, shadows, soft,\n"
    "                      shadow_samples, light_radius, reflections, refraction, cutouts, gi, ao, ao_radius,\n"
    "                      aperture, focus, ambient, sky, exposure, tonemap, debug)\n"
    "  --width W --height H\n"
    "  --frames N          render N frames, then write outputs and exit\n"
    "  --screenshot PATH   PNG written at exit (with --frames)\n"
    "  --stats PATH        JSON timings written at exit (with --frames)\n"
    "  --hold KEYS         with --frames: hold these keys throughout, e.g. w,shift\n"
    "                      (w a s d q e space shift)\n"
    "  --look DX,DY        with --frames: one right-button mouse drag of DX,DY pixels\n"
    "  --camera X,Y,Z,PITCH,YAW  start pose, angles in degrees\n"
    "  --speed U           camera speed in units per second\n"
    "  --turn DEG          with --frames: turn right by DEG degrees per second\n"
    "  --record DIR        with --frames: write every frame to DIR as PNG, stepping time by 1/60 s\n"
    "  --fixed-step        step time by 1/60 s per frame without writing frames (times a recorded path)\n"
    "  --hidden            do not show the window\n"
    "  --novsync           present without waiting for the display\n"
    "  --validation        enable the Vulkan validation layers\n";

} // namespace

AppOptions AppOptions::parse(int argc, char** argv)
{
    AppOptions o;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };

        if (arg == "--scene") o.scene = next();
        else if (arg == "--size") o.sceneSize = std::atoi(next().c_str());
        else if (arg == "--then") o.secondScene = next();
        else if (arg == "--renderer") o.renderer = next();
        else if (arg == "--width") o.width = static_cast<uint32_t>(std::atoi(next().c_str()));
        else if (arg == "--height") o.height = static_cast<uint32_t>(std::atoi(next().c_str()));
        else if (arg == "--frames") o.captureFrames = std::atoi(next().c_str());
        else if (arg == "--screenshot") o.screenshotPath = next();
        else if (arg == "--stats") o.statsPath = next();
        else if (arg == "--hold") o.heldKeys = next();
        else if (arg == "--look") {
            const std::string pair = next();
            const size_t comma = pair.find(',');
            if (comma != std::string::npos) {
                o.lookX = std::atoi(pair.substr(0, comma).c_str());
                o.lookY = std::atoi(pair.substr(comma + 1).c_str());
            }
        }
        else if (arg == "--record") { o.recordDir = next(); o.fixedStep = true; }
        else if (arg == "--fixed-step") o.fixedStep = true;
        else if (arg == "--speed") o.cameraSpeed = static_cast<float>(std::atof(next().c_str()));
        else if (arg == "--turn") o.turnRate = static_cast<float>(std::atof(next().c_str()));
        else if (arg == "--camera") {
            std::string list = next();
            for (size_t at = 0; at <= list.size();) {
                const size_t comma = std::min(list.find(',', at), list.size());
                o.cameraPose.push_back(static_cast<float>(std::atof(list.substr(at, comma - at).c_str())));
                at = comma + 1;
            }
        }
        else if (arg == "--hidden") o.hidden = true;
        else if (arg == "--novsync") o.vsync = false;
        else if (arg == "--validation") o.validation = true;
        else if (arg == "--set") {
            const std::string pair = next();
            const size_t eq = pair.find('=');
            if (eq != std::string::npos) {
                o.rendererOptions.emplace_back(pair.substr(0, eq), pair.substr(eq + 1));
            }
        } else {
            std::printf("%s", kUsage);
            std::exit(arg == "--help" ? 0 : 1);
        }
    }
    if (o.captureFrames > 0) {
        o.vsync = false;
    }
    if (o.width == 0 || o.height == 0) {
        o.width = 1700;
        o.height = 900;
    }
    return o;
}
