#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec3 inColor;
layout(location = 3) in vec2 inTexCoord;

layout(location = 0) out vec3 outWorldNormal;
layout(location = 1) out vec3 outWorldPosition;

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

struct MaterialData {
    uvec4 parameters[16];
};

layout(set = 1, binding = 1, std430) readonly buffer MaterialBuffer {
    MaterialData materials[];
};

layout(push_constant) uniform ObjectData {
    mat4 model;
    vec4 color;
    uvec4 metadata;
} objectData;

const uint STEEPNESS_SLOT = 3u;
const uint TIME_SCALE_SLOT = 4u;
const uint FIRST_WAVE_SLOT = 5u;
const uint GRAVITY_SLOT = 9u;
const uint WAVE_COUNT = 4u;
const float TWO_PI = 6.28318530718;

float loadFloat(MaterialData material, uint slot) {
    return uintBitsToFloat(material.parameters[slot].x);
}

vec4 loadFloat4(MaterialData material, uint slot) {
    return uintBitsToFloat(material.parameters[slot]);
}

void accumulateGerstnerWave(
    vec4 wave,
    vec2 horizontalPosition,
    float time,
    float gravity,
    float steepness,
    inout vec3 displacedPosition,
    inout vec3 positionDerivativeX,
    inout vec3 positionDerivativeZ) {
    vec2 direction = wave.xy;
    float directionLength = length(direction);
    if (directionLength < 0.0001 || abs(wave.w) < 0.000001) {
        return;
    }
    direction /= directionLength;

    float wavelength = max(abs(wave.z), 0.01);
    float amplitude = wave.w;
    float waveNumber = TWO_PI / wavelength;
    float angularFrequency = sqrt(max(gravity, 0.0001) * waveNumber);
    float phase = waveNumber * dot(direction, horizontalPosition)
                - angularFrequency * time;
    float sinePhase = sin(phase);
    float cosinePhase = cos(phase);

    float waveSteepness = steepness / float(WAVE_COUNT);
    float horizontalAmplitude = waveSteepness / waveNumber;

    displacedPosition.x += direction.x * horizontalAmplitude * cosinePhase;
    displacedPosition.y += amplitude * sinePhase;
    displacedPosition.z += direction.y * horizontalAmplitude * cosinePhase;

    positionDerivativeX += vec3(
        -waveSteepness * direction.x * direction.x * sinePhase,
         amplitude * waveNumber * direction.x * cosinePhase,
        -waveSteepness * direction.x * direction.y * sinePhase);

    positionDerivativeZ += vec3(
        -waveSteepness * direction.x * direction.y * sinePhase,
         amplitude * waveNumber * direction.y * cosinePhase,
        -waveSteepness * direction.y * direction.y * sinePhase);
}

void main() {
    MaterialData material = materials[objectData.metadata.y];
    float steepness = clamp(loadFloat(material, STEEPNESS_SLOT), 0.0, 0.99);
    float timeScale = loadFloat(material, TIME_SCALE_SLOT);
    float gravity = max(loadFloat(material, GRAVITY_SLOT), 0.0001);
    float time = frameData.cameraPositionTime.w * timeScale;

    vec3 worldPosition = vec3(objectData.model * vec4(inPosition, 1.0));
    vec2 horizontalPosition = worldPosition.xz;
    vec3 displacedPosition = worldPosition;
    vec3 positionDerivativeX = vec3(1.0, 0.0, 0.0);
    vec3 positionDerivativeZ = vec3(0.0, 0.0, 1.0);

    for (uint waveIndex = 0u; waveIndex < WAVE_COUNT; ++waveIndex) {
        accumulateGerstnerWave(
            loadFloat4(material, FIRST_WAVE_SLOT + waveIndex),
            horizontalPosition,
            time,
            gravity,
            steepness,
            displacedPosition,
            positionDerivativeX,
            positionDerivativeZ);
    }

    outWorldNormal = normalize(cross(positionDerivativeZ, positionDerivativeX));
    outWorldPosition = displacedPosition;
    gl_Position = frameData.viewProjection * vec4(displacedPosition, 1.0);
}
