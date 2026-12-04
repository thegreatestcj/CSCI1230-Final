#version 330 core

// G-buffer outputs
layout(location = 0) out vec4 gPosition;
layout(location = 1) out vec4 gNormal;
layout(location = 2) out vec4 gDiffuse;
layout(location = 3) out vec4 gAmbient;
layout(location = 4) out vec4 gSpecular;

in vec3 worldPos;
in vec3 worldNormal;
in vec2 texCoord;

uniform float kd;

uniform vec3 materialAmbient;
uniform vec3 materialDiffuse;
uniform vec3 materialSpecular;
uniform float shininess;

// Existing texture mapping uniforms
uniform sampler2D diffuseTexture;
uniform bool useTexture;
uniform vec2 textureRepeat;
uniform float textureBlend;

void main() {
    // Preserve Project 5 diffuse and texture blending
    vec3 diffuseBase = kd * materialDiffuse;

    if (useTexture) {
        vec3 textureColor = texture(diffuseTexture, texCoord * textureRepeat).rgb;
        float b = clamp(textureBlend, 0.0, 1.0);
        diffuseBase = (1.0 - b) * kd * materialDiffuse + b * textureColor;
    }

    // Store fragment attributes instead of calculating lighting
    gPosition = vec4(worldPos, 1.0);
    gNormal = vec4(normalize(worldNormal), 1.0);
    gDiffuse = vec4(diffuseBase, 1.0);
    gAmbient = vec4(materialAmbient, 1.0);

    // Pack shininess into the unused alpha channel
    gSpecular = vec4(materialSpecular, shininess);
}