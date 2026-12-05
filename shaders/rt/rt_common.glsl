// Shared by all ray tracing stages. Keep in sync with the Gpu* structs in rt_raytracer.cpp.

const float PI = 3.14159265358979;

const uint FLAG_ANTIALIAS = 1u << 0;
const uint FLAG_SHADOWS = 1u << 1;
const uint FLAG_SOFT_SHADOWS = 1u << 2;
const uint FLAG_REFLECTIONS = 1u << 3;
const uint FLAG_REFRACTION = 1u << 4;
const uint FLAG_GI = 1u << 5;
const uint FLAG_TONEMAP = 1u << 6;
const uint FLAG_CUTOUTS = 1u << 7;

const int DEBUG_NORMALS = 1;
const int DEBUG_BASE_COLOR = 2;
const int DEBUG_DEPTH = 3;
const int DEBUG_AO = 4;

const uint MASK_OPAQUE = 0x01u;
const uint MASK_ALL = 0xFFu;

struct HitPayload {
    vec3 position;
    float t; // < 0 on a miss
    vec3 normal; // interpolated vertex normal in world space, not flipped
    float metallic;
    vec3 baseColor;
    float roughness;
    vec3 emissive;
    float transmission;
    float ior;
};

layout(set = 0, binding = 3) uniform Frame {
    mat4 viewInverse;
    vec4 camera; // tanHalfFovY, aspect, aperture, focusDistance
    vec4 sky; // rgb, intensity
    vec4 ambient; // rgb, aoRadius
    vec4 misc; // exposure, lightRadiusScale
    uint frameIndex;
    uint accumulatedFrames;
    uint lightCount;
    uint maxBounces;
    uint samplesPerPixel;
    uint shadowSamples;
    uint aoSamples;
    uint flags;
    int debugView;
} frame;

bool hasFlag(uint flag)
{
    return (frame.flags & flag) != 0u;
}

// PCG hash random numbers.
uint pcg(inout uint state)
{
    state = state * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

float rnd(inout uint state)
{
    return float(pcg(state) >> 8) * (1.0 / 16777216.0);
}

vec2 rnd2(inout uint state)
{
    float a = rnd(state);
    float b = rnd(state);
    return vec2(a, b);
}

vec2 sampleDisk(vec2 u)
{
    float r = sqrt(u.x);
    float phi = 2.0 * PI * u.y;
    return r * vec2(cos(phi), sin(phi));
}

vec3 sampleSphere(vec2 u)
{
    float z = 1.0 - 2.0 * u.x;
    float r = sqrt(max(0.0, 1.0 - z * z));
    float phi = 2.0 * PI * u.y;
    return vec3(r * cos(phi), r * sin(phi), z);
}

void basis(vec3 n, out vec3 t, out vec3 b)
{
    vec3 up = abs(n.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    t = normalize(cross(up, n));
    b = cross(n, t);
}

vec3 sampleCosineHemisphere(vec3 n, vec2 u)
{
    vec3 t, b;
    basis(n, t, b);
    vec2 d = sampleDisk(u);
    float z = sqrt(max(0.0, 1.0 - dot(d, d)));
    return normalize(t * d.x + b * d.y + n * z);
}

vec3 skyRadiance(vec3 dir)
{
    float t = clamp(0.5 * (dir.y + 1.0), 0.0, 1.0);
    return mix(vec3(1.0), frame.sky.rgb, t) * frame.sky.a;
}
