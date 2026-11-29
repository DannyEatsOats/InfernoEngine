#version 450

layout(location = 0) out uint outEntityID;

layout(push_constant) uniform ObjectData {
    mat4 model;
    vec4 color;
    uvec4 metadata;
} objectData;

void main() {
    outEntityID = objectData.metadata.x;
}
