#version 450

layout(location = 0) in vec3 inWorldNormal;
layout(location = 1) in vec2 inTexCoord;

layout(location = 0) out vec4 outAlbedoMetallic;
layout(location = 1) out vec4 outNormalRoughness;
layout(location = 2) out uint outEntityID;

struct MaterialData {
    uvec4 parameters[16];
};

layout(set = 1, binding = 0) uniform sampler2D albedoTexture;
layout(set = 1, binding = 1, std430) readonly buffer MaterialBuffer {
    MaterialData materials[];
};

layout(push_constant) uniform ObjectData {
    mat4 model;
    vec4 color;
    uvec4 metadata;
} objectData;

void main() {
    MaterialData material = materials[objectData.metadata.y];
    vec4 baseColor = uintBitsToFloat(material.parameters[0]);
    float metallic = clamp(uintBitsToFloat(material.parameters[2].x), 0.0, 1.0);
    float roughness = clamp(uintBitsToFloat(material.parameters[3].x), 0.0, 1.0);

    vec3 albedo = texture(albedoTexture, inTexCoord).rgb
                * baseColor.rgb
                * objectData.color.rgb;

    outAlbedoMetallic = vec4(albedo, metallic);
    outNormalRoughness = vec4(normalize(inWorldNormal), roughness);
    outEntityID = objectData.metadata.x;
}
