// Per-object data of the scene passes (forward and geometry). The defines map
// the OpenGL original's uniform names onto the push constant block.

struct Vertex {
    vec3 position;
    float uv_x;
    vec3 normal;
    float uv_y;
    vec4 color;
};

layout(buffer_reference, std430) readonly buffer VertexBuffer {
    Vertex vertices[];
};

layout(push_constant, std430) uniform Object {
    mat4 model;
    VertexBuffer vertexBuffer;
    int textureIndex; // < 0: no texture
    float blend;
    vec4 ambient;  // rgb, w: texture repeat u
    vec4 diffuse;  // rgb, w: texture repeat v
    vec4 specular; // rgb, w: shininess
} object;

#ifdef DEFERRED_FRAGMENT
layout(set = 0, binding = 1) uniform sampler2D allTextures[];

#define materialAmbient (object.ambient.rgb)
#define materialDiffuse (object.diffuse.rgb)
#define materialSpecular (object.specular.rgb)
#define shininess (object.specular.a)
#define useTexture (object.textureIndex >= 0)
#define diffuseTexture allTextures[nonuniformEXT(max(object.textureIndex, 0))]
#define textureRepeat vec2(object.ambient.a, object.diffuse.a)
#define textureBlend (object.blend)
#endif
