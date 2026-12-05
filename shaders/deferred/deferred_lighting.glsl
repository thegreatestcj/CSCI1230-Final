// Lighting pass of the OpenGL original (lighting.frag). RT_SHADOWS adds the shadow rays.

#include "deferred_common.glsl"

// G-buffer textures
layout(set = 0, binding = 1) uniform sampler2D gPosition;
layout(set = 0, binding = 2) uniform sampler2D gNormal;
layout(set = 0, binding = 3) uniform sampler2D gDiffuse;
layout(set = 0, binding = 4) uniform sampler2D gAmbient;
layout(set = 0, binding = 5) uniform sampler2D gSpecular;

layout(location = 0) in vec2 texCoord;

layout(location = 0) out vec4 fragColor;

#ifdef RT_SHADOWS
// Hybrid addition, not in the OpenGL original: shadow rays into the ray tracer's scene.
layout(set = 1, binding = 0) uniform accelerationStructureEXT topLevelAS;

float visibility(vec3 origin, vec3 direction, float maxDistance) {
    rayQueryEXT query;
    // Cut-out geometry is the only non-opaque kind; it casts no shadow here
    rayQueryInitializeEXT(query, topLevelAS, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsCullNoOpaqueEXT, 0x01,
        origin, 0.0, direction, maxDistance);
    while (rayQueryProceedEXT(query)) { }
    return rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;
}
#endif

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
#ifdef RT_SHADOWS
    // Hybrid: shaded areas keep their texture, which the diffuse buffer holds
    color = ka * diffuseBase;
#endif

    for (int i = 0; i < lightCount; i++) {
        vec3 L;
        float attenuation = 1.0;
        float falloff = 1.0;
        float lightDistance = 1.0e30;

        // Directional light
        if (lights[i].type == 1) {
            L = normalize(-lights[i].direction);
        }

        // Point and spot lights
        else {
            vec3 toLight = lights[i].position - worldPos;
            float distanceToLight = length(toLight);
            L = toLight / max(distanceToLight, 0.00001);
            lightDistance = distanceToLight;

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

#ifdef RT_SHADOWS
        // One shadow ray per light that reaches this pixel. The offset covers the
        // rounding of the 16-bit float position buffer.
        if (diffuse > 0.0 && attenuation * falloff > 0.002) {
            float bias = 0.002 + max(max(abs(worldPos.x), abs(worldPos.y)), abs(worldPos.z)) / 1024.0;
            attenuation *= visibility(worldPos + N * bias, L, lightDistance - bias);
        }
#endif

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

#ifdef RT_SHADOWS
    // Hybrid: the ray tracer's ACES tone curve instead of clipping
    color = (color * (2.51 * color + 0.03)) / (color * (2.43 * color + 0.59) + 0.14);
#endif
    fragColor = vec4(clamp(color, 0.0, 1.0), 1.0);
}
