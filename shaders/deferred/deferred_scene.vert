#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_buffer_reference : require

#include "deferred_common.glsl"
#include "deferred_object.glsl"

layout(location = 0) out vec3 worldPos;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec2 texCoord;

void main() {
    Vertex v = object.vertexBuffer.vertices[gl_VertexIndex];
    vec3 position = v.position;
    vec3 normal = v.normal;
    vec2 uv = vec2(v.uv_x, v.uv_y);

    mat4 model = object.model;
    mat4 mvp = viewproj * model;
    mat3 normalMatrix = transpose(inverse(mat3(model)));

    vec4 worldPosition = model * vec4(position, 1.0);
    worldPos = worldPosition.xyz;
    worldNormal = normalize(normalMatrix * normal);
    texCoord = uv;

    gl_Position = mvp * vec4(position, 1.0);
}
