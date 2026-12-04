#version 330 core

struct Light {
    int type;
    vec3 color;
    vec3 position;
    vec3 direction;
    vec3 attenuation;
    float angle;
    float penumbra;
};

uniform Light lights[128];
uniform int lightCount;

uniform vec3 cameraPos;

uniform float ka;
uniform float ks;

// G-buffer textures
uniform sampler2D gPosition;
uniform sampler2D gNormal;
uniform sampler2D gDiffuse;
uniform sampler2D gAmbient;
uniform sampler2D gSpecular;

in vec2 texCoord;

out vec4 fragColor;

void main() {
    // Retrieve geometry information from G-buffer
    vec4 positionData = texture(gPosition, texCoord);

    // Skip pixels without geometry
    if (positionData.a < 0.5) {
        fragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    vec3 worldPos = positionData.rgb;
    vec3 worldNormal = texture(gNormal, texCoord).rgb;

    // Retrieve material information
    vec3 diffuseBase = texture(gDiffuse, texCoord).rgb;
    vec3 materialAmbient = texture(gAmbient, texCoord).rgb;

    vec4 specularData = texture(gSpecular, texCoord);
    vec3 materialSpecular = specularData.rgb;
    float shininess = specularData.a;

    vec3 N = normalize(worldNormal);
    vec3 V = normalize(cameraPos - worldPos);

    // Global ambient contribution
    vec3 color = ka * materialAmbient;

    for (int i = 0; i < lightCount; i++) {
        vec3 L;
        float attenuation = 1.0;
        float falloff = 1.0;

        // Directional light
        if (lights[i].type == 1) {
            L = normalize(-lights[i].direction);
        }

        // Point and spot lights
        else {
            vec3 toLight = lights[i].position - worldPos;
            float distanceToLight = length(toLight);
            L = toLight / max(distanceToLight, 0.00001);

            vec3 f = lights[i].attenuation;
            float denominator = f.x + f.y * distanceToLight + f.z * distanceToLight * distanceToLight;
            attenuation = min(1.0, 1.0 / max(denominator, 0.00001));

            // Spotlight angular falloff
            if (lights[i].type == 2) {
                vec3 spotDir = normalize(lights[i].direction);
                float theta = acos(clamp(dot(-L, spotDir), -1.0, 1.0));

                float outer = lights[i].angle;
                float inner = max(0.0, outer - lights[i].penumbra);

                if (theta >= outer) {
                    falloff = 0.0;
                } else if (theta > inner && outer > inner) {
                    float t = (theta - inner) / (outer - inner);
                    falloff = 1.0 - (3.0 * t * t - 2.0 * t * t * t);
                }
            }
        }

        // Diffuse
        float diffuse = max(dot(N, L), 0.0);

        // Specular: Phong reflection model
        float specular = 0.0;

        if (diffuse > 0.0) {
            vec3 R = normalize(2.0 * dot(N, L) * N - L);
            float reflected = max(dot(R, V), 0.0);

            if (reflected > 0.0) {
                specular = shininess > 0.0 ? pow(reflected, shininess) : 1.0;
            }
        }

        vec3 diffuseColor = diffuseBase * diffuse;
        vec3 specularColor = ks * materialSpecular * specular;

        color += attenuation * falloff * lights[i].color * (diffuseColor + specularColor);
    }

    fragColor = vec4(clamp(color, 0.0, 1.0), 1.0);
}