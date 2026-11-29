#version 450

layout(location = 0) in vec3 inPosition;

layout(set = 0, binding = 0, std140) uniform FrameData {
    mat4 view;
    mat4 projection;
    mat4 viewProjection;
    vec4 cameraPositionTime;
    vec4 viewportSize;
    vec4 directionalLightDirection;
    vec4 directionalLightColorIntensity;
    vec4 lightingSettings;
    uvec4 lightCounts;
} frameData;

layout(push_constant) uniform ObjectData {
    mat4 model;
    vec4 color;
    uvec4 metadata;
} objectData;

void main() {
    gl_Position = frameData.viewProjection
                * objectData.model
                * vec4(inPosition, 1.0);
}
