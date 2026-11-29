#version 450

layout(location = 0) in vec3 inPosition;

layout(push_constant) uniform ShadowObjectData {
    mat4 lightViewProjection;
    mat4 model;
} objectData;

void main() {
    gl_Position = objectData.lightViewProjection
                * objectData.model
                * vec4(inPosition, 1.0);
}
