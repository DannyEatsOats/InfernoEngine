#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec3 inColor;
layout(location = 3) in vec2 inTexCoord;

layout(location = 0) out vec3 outWorldNormal;
layout(location = 1) out vec2 outTexCoord;

layout(set = 0, binding = 0, std140) uniform FrameData {
    mat4 view;
    mat4 projection;
    mat4 viewProjection;
    vec4 cameraPositionTime;
    vec4 viewportSize;
} frameData;

layout(push_constant) uniform ObjectData {
    mat4 model;
    vec4 color;
    uvec4 metadata;
} objectData;

void main() {
    gl_Position = frameData.viewProjection * objectData.model * vec4(inPosition, 1.0);

    mat3 normalMatrix = transpose(inverse(mat3(objectData.model)));
    outWorldNormal = normalize(normalMatrix * inNormal);
    outTexCoord = inTexCoord;
}
