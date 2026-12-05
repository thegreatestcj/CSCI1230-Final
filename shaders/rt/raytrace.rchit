#version 460
#extension GL_EXT_ray_tracing : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_GOOGLE_include_directive : require

#include "rt_common.glsl"

#include "rt_scene.glsl"

layout(location = 0) rayPayloadInEXT HitPayload payload;
hitAttributeEXT vec2 attribs;

void main()
{
    Instance instance = instances[gl_InstanceCustomIndexEXT];

    uint base = instance.firstIndex + 3u * uint(gl_PrimitiveID);
    Vertex v0 = instance.vertices.vertices[instance.indices.indices[base + 0u]];
    Vertex v1 = instance.vertices.vertices[instance.indices.indices[base + 1u]];
    Vertex v2 = instance.vertices.vertices[instance.indices.indices[base + 2u]];

    vec3 bary = vec3(1.0 - attribs.x - attribs.y, attribs.x, attribs.y);
    vec3 position = v0.position * bary.x + v1.position * bary.y + v2.position * bary.z;
    vec3 normal = v0.normal * bary.x + v1.normal * bary.y + v2.normal * bary.z;
    vec2 uv = vec2(v0.u, v0.v) * bary.x + vec2(v1.u, v1.v) * bary.y + vec2(v2.u, v2.v) * bary.z;
    vec4 vertexColor = v0.color * bary.x + v1.color * bary.y + v2.color * bary.z;

    Material material = materials[instance.material];
    vec3 baseColor = material.baseColor.rgb * vertexColor.rgb;
    if (material.colorTexture >= 0) {
        vec3 texel = textureLod(textures[nonuniformEXT(material.colorTexture)], uv, 0.0).rgb;
        baseColor *= pow(texel, vec3(2.2));
    }

    payload.position = vec3(gl_ObjectToWorldEXT * vec4(position, 1.0));
    payload.t = gl_HitTEXT;
    payload.normal = normalize((normal * gl_WorldToObjectEXT).xyz);
    payload.metallic = material.metallic;
    payload.baseColor = baseColor;
    payload.roughness = material.roughness;
    payload.emissive = material.emissive;
    payload.transmission = material.transmission;
    payload.ior = material.ior;
}
