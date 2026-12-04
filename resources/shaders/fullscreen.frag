#version 330 core

in vec2 texCoord;

uniform sampler2D colorTexture;
uniform sampler2D depthTexture;

uniform int renderMode;
uniform float nearPlane;
uniform float farPlane;

out vec4 fragColor;

void main() {
    // Original forward-rendered color
    if (renderMode == 0) {
        fragColor = texture(colorTexture, texCoord);
        return;
    }

    float depth = texture(depthTexture, texCoord).r;

    // Linearized depth visualization
    if (renderMode == 1) {
        float z = depth * 2.0 - 1.0;

        float linearDepth = (2.0 * nearPlane * farPlane) /
                            (farPlane + nearPlane - z * (farPlane - nearPlane));

        float normalizedDepth = clamp((linearDepth - nearPlane) / (farPlane - nearPlane), 0.0, 1.0);

        fragColor = vec4(vec3(normalizedDepth), 1.0);
        return;
    }

    // Background contains no geometry
    if (depth >= 1.0) {
        fragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    vec3 data = texture(colorTexture, texCoord).rgb;

    // Position: map signed, unbounded coordinates into visible RGB
    if (renderMode == 2) {
        data = 0.5 + 0.5 * data / (1.0 + abs(data));
    }

    // Normal: map [-1, 1] to [0, 1]
    else if (renderMode == 3) {
        data = normalize(data) * 0.5 + 0.5;
    }

    // Diffuse, ambient and specular display directly
    fragColor = vec4(clamp(data, 0.0, 1.0), 1.0);
}