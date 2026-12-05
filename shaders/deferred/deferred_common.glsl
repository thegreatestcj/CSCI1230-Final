// Shared by the deferred path's shaders. The names match the uniforms of the
// OpenGL original so the shader bodies stay unchanged.

struct Light {
    int type; // 0 point, 1 directional, 2 spot
    vec3 color;
    vec3 position;
    vec3 direction;
    vec3 attenuation;
    float angle;
    float penumbra;
};

layout(set = 0, binding = 0, std140) uniform Frame {
    mat4 viewproj;
    vec3 cameraPos;
    float ka;
    float kd;
    float ks;
    int lightCount;
    Light lights[128];
};
