#version 330 core



//Phong implementation, including directional, point, and spot lights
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
uniform float kd;
uniform float ks;

uniform vec3 materialAmbient;
uniform vec3 materialDiffuse;
uniform vec3 materialSpecular;
uniform float shininess;


// Texture mapping
//extracredit 1
uniform sampler2D diffuseTexture;
uniform bool useTexture;
uniform vec2 textureRepeat;
uniform float textureBlend;

in vec3 worldPos;
in vec3 worldNormal;
in vec2 texCoord;

out vec4 fragColor;

void main() {
    vec3 N = normalize(worldNormal);
    vec3 V = normalize(cameraPos - worldPos);

    // Sample texture and blend with material diffuse color
    //extra credit1
    vec3 diffuseBase = kd * materialDiffuse;

    if (useTexture) {
        vec3 textureColor = texture(diffuseTexture, texCoord * textureRepeat).rgb;
        float b = clamp(textureBlend, 0.0, 1.0);
        diffuseBase = (1.0 - b) * kd * materialDiffuse + b * textureColor;
    }



    // Global ambient contribution
    vec3 color = ka * materialAmbient;

    for (int i = 0; i < lightCount; i++) {
        vec3 L;
        float attenuation = 1.0;
        float falloff = 1.0;

        // Directional light: direction is constant
        if (lights[i].type == 1) {
            L = normalize(-lights[i].direction);
        }

        // Point and spot lights: direction depends on fragment position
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

        // Diffuse: Lambert cosine law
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

        // Combine light and material contributions
        vec3 diffuseColor = diffuseBase * diffuse;




        //math is linear interpolation
        //b is the blend value in the JSON material.
        //At 0, the object uses only its material diffuse color;
        //at 1, it uses only the texture color for the diffuse component.




        vec3 specularColor = ks * materialSpecular * specular;


        color += attenuation * falloff * lights[i].color * (diffuseColor + specularColor);
    }


    fragColor = vec4(clamp(color, 0.0, 1.0), 1.0);
}