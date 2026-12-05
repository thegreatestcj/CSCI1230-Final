// Scene data read by the hit shaders. Keep in sync with the Gpu* structs in rt_raytracer.cpp.

struct Vertex {
    vec3 position;
    float u;
    vec3 normal;
    float v;
    vec4 color;
};

layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer VertexBuffer {
    Vertex vertices[];
};

layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer IndexBuffer {
    uint indices[];
};

struct Instance {
    VertexBuffer vertices;
    IndexBuffer indices;
    uint firstIndex;
    uint material;
    uint pad0;
    uint pad1;
};

struct Material {
    vec4 baseColor;
    vec3 emissive;
    float metallic;
    float roughness;
    float transmission;
    float ior;
    int colorTexture;
    float alphaCutoff; // > 0: texels with less alpha are holes
    float pad0;
    float pad1;
    float pad2;
};

layout(set = 0, binding = 4, std430) readonly buffer Instances {
    Instance instances[];
};

layout(set = 0, binding = 5, std430) readonly buffer Materials {
    Material materials[];
};

layout(set = 0, binding = 7) uniform sampler2D textures[];
