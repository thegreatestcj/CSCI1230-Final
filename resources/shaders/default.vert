#version 330 core

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;

uniform mat4 mvp;
uniform mat4 model;
uniform mat3 normalMatrix;

out vec3 worldPos;
out vec3 worldNormal;
out vec2 texCoord;

void main() {
    vec4 worldPosition = model * vec4(position, 1.0);
    worldPos = worldPosition.xyz;
    worldNormal = normalize(normalMatrix * normal);
    texCoord = uv;

    gl_Position = mvp * vec4(position, 1.0);
}