#version 450

layout(location = 0) in vec3 inWorldNormal;
layout(location = 1) in vec3 inWorldPosition;

layout(location = 0) out vec4 outColor;
layout(location = 1) out uint outEntityID;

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

struct PointLight {
    vec4 positionRange;
    vec4 colorIntensity;
    vec4 shape;
    vec4 shadowSettings;
    vec4 shadowFilterSettings;
};

struct SpotLight {
    vec4 positionRange;
    vec4 directionInnerConeCos;
    vec4 colorIntensity;
    vec4 outerConeCos;
    vec4 shadowSettings;
    vec4 shadowFilterSettings;
};

layout(set = 2, binding = 0, std430) readonly buffer PointLightBuffer {
    PointLight pointLights[];
};

layout(set = 2, binding = 1, std430) readonly buffer SpotLightBuffer {
    SpotLight spotLights[];
};

layout(set = 2, binding = 2, std430) readonly buffer TilePointLightCountBuffer {
    uint tilePointLightCounts[];
};

layout(set = 2, binding = 3, std430) readonly buffer TilePointLightIndexBuffer {
    uint tilePointLightIndices[];
};

layout(set = 2, binding = 4, std430) readonly buffer TileSpotLightCountBuffer {
    uint tileSpotLightCounts[];
};

layout(set = 2, binding = 5, std430) readonly buffer TileSpotLightIndexBuffer {
    uint tileSpotLightIndices[];
};

layout(set = 2, binding = 6, std140) uniform DirectionalShadowData {
    mat4 viewProjection;
    vec4 settings;
    vec4 filterSettings;
} directionalShadow;

layout(set = 2, binding = 7) uniform sampler2DShadow directionalShadowMap;

layout(set = 2, binding = 8, std140) uniform SpotShadowData {
    mat4 viewProjections[8];
    vec4 settings;
} spotShadow;

layout(set = 2, binding = 9) uniform sampler2DArrayShadow spotShadowMaps;

layout(set = 2, binding = 10, std140) uniform PointShadowData {
    vec4 settings;
} pointShadow;

layout(set = 2, binding = 11) uniform samplerCubeArrayShadow pointShadowMaps;

layout(push_constant) uniform ObjectData {
    mat4 model;
    vec4 color;
    uvec4 metadata;
} objectData;

const uint WATER_COLOR_SLOT = 0u;
const uint METALLIC_SLOT = 1u;
const uint ROUGHNESS_SLOT = 2u;
const uint GRAVITY_SLOT = 9u;
const uint RIPPLE_SETTINGS_SLOT = 10u;
const uint RIPPLE_WIND_DIRECTION_SLOT = 11u;
const uint RIPPLE_SHARPNESS_SLOT = 12u;
const uint OPACITY_SLOT = 13u;
const uint RIPPLE_COUNT = 8u;
const uint MAX_POINT_LIGHTS_PER_TILE = 128u;
const uint MAX_SPOT_LIGHTS_PER_TILE = 64u;
const float TWO_PI = 6.28318530718;
const float PI = 3.14159265359;

const vec2 RIPPLE_DIRECTIONS[RIPPLE_COUNT] = vec2[](
    vec2(1.0, 0.0),
    vec2(0.9239, 0.3827),
    vec2(0.7071, -0.7071),
    vec2(0.3827, 0.9239),
    vec2(-0.2588, 0.9659),
    vec2(0.8660, -0.5),
    vec2(-0.6088, -0.7934),
    vec2(0.1305, -0.9914));

const float RIPPLE_WAVELENGTH_FACTORS[RIPPLE_COUNT] = float[](
    1.0, 0.73, 1.41, 0.52, 1.82, 0.39, 1.19, 0.61);

const float RIPPLE_PHASE_OFFSETS[RIPPLE_COUNT] = float[](
    0.0, 1.7, 3.1, 4.6, 2.2, 5.4, 0.9, 3.8);

float loadFloat(MaterialData material, uint slot) {
    return uintBitsToFloat(material.parameters[slot].x);
}

vec2 loadFloat2(MaterialData material, uint slot) {
    return uintBitsToFloat(material.parameters[slot].xy);
}

vec4 loadFloat4(MaterialData material, uint slot) {
    return uintBitsToFloat(material.parameters[slot]);
}

vec2 calculateRippleSlope(MaterialData material) {
    vec4 settings = loadFloat4(material, RIPPLE_SETTINGS_SLOT);
    float normalStrength = max(settings.x, 0.0);
    float medianWavelength = max(abs(settings.y), 0.01);
    float speedScale = settings.z;
    float amplitudeOverLength = max(settings.w, 0.0);
    float sharpness = clamp(
        loadFloat(material, RIPPLE_SHARPNESS_SLOT), 1.0, 8.0);
    float gravity = max(loadFloat(material, GRAVITY_SLOT), 0.0001);

    vec2 windDirection = loadFloat2(material, RIPPLE_WIND_DIRECTION_SLOT);
    if (length(windDirection) < 0.0001) {
        windDirection = vec2(1.0, 0.0);
    } else {
        windDirection = normalize(windDirection);
    }
    mat2 windRotation = mat2(
        windDirection.x, windDirection.y,
       -windDirection.y, windDirection.x);

    vec2 slope = vec2(0.0);
    float time = frameData.cameraPositionTime.w * speedScale;
    for (uint rippleIndex = 0u; rippleIndex < RIPPLE_COUNT; ++rippleIndex) {
        vec2 direction = normalize(
            windRotation * RIPPLE_DIRECTIONS[rippleIndex]);
        float wavelength = max(
            medianWavelength * RIPPLE_WAVELENGTH_FACTORS[rippleIndex], 0.01);
        float amplitude = wavelength * amplitudeOverLength;
        float waveNumber = TWO_PI / wavelength;
        float angularFrequency = sqrt(gravity * waveNumber);
        float phase = waveNumber * dot(direction, inWorldPosition.xz)
                    - angularFrequency * time
                    + RIPPLE_PHASE_OFFSETS[rippleIndex];

        float sinePhase = sin(phase);
        float cosinePhase = cos(phase);
        float waveShape = max(0.5 * (sinePhase + 1.0), 0.0001);
        float shapeDerivative = 0.5 * sharpness
                              * pow(waveShape, sharpness - 1.0)
                              * cosinePhase;

        // Filter wavelengths that are too small at the current pixel density.
        float phaseFootprint = fwidth(phase);
        float samplingAttenuation =
            1.0 - smoothstep(0.75, 1.5, phaseFootprint);

        slope += direction * amplitude * waveNumber * shapeDerivative
               * samplingAttenuation;
    }

    return slope * normalStrength;
}

float calculateRangeAttenuation(
    float distanceSquared, float range, float sourceRadius) {
    if (range <= 0.0) {
        return 0.0;
    }

    float normalizedDistanceSquared = distanceSquared / (range * range);
    float rangeFade = clamp(
        1.0 - normalizedDistanceSquared * normalizedDistanceSquared,
        0.0, 1.0);
    float minimumDistanceSquared = max(
        sourceRadius * sourceRadius, 0.0001);
    return (rangeFade * rangeFade) /
           max(distanceSquared, minimumDistanceSquared);
}

float distributionGGX(vec3 normal, vec3 halfVector, float roughness) {
    float alpha = roughness * roughness;
    float alphaSquared = alpha * alpha;
    float normalDotHalf = max(dot(normal, halfVector), 0.0);
    float denominator = normalDotHalf * normalDotHalf
                      * (alphaSquared - 1.0) + 1.0;
    return alphaSquared /
           max(PI * denominator * denominator, 0.000001);
}

float geometrySchlickGGX(float normalDotDirection, float roughness) {
    float adjustedRoughness = roughness + 1.0;
    float k = adjustedRoughness * adjustedRoughness / 8.0;
    return normalDotDirection /
           max(normalDotDirection * (1.0 - k) + k, 0.000001);
}

vec3 fresnelSchlick(float cosine, vec3 baseReflectance) {
    float factor = pow(clamp(1.0 - cosine, 0.0, 1.0), 5.0);
    return baseReflectance + (vec3(1.0) - baseReflectance) * factor;
}

float calculateDirectionalShadow(
    vec3 worldPosition, vec3 normal, vec3 surfaceToLight) {
    if (directionalShadow.settings.x < 0.5) {
        return 1.0;
    }

    vec4 lightClip = directionalShadow.viewProjection
                   * vec4(worldPosition, 1.0);
    vec3 lightNdc = lightClip.xyz / lightClip.w;
    vec2 shadowUV = lightNdc.xy * 0.5 + 0.5;
    if (lightNdc.z <= 0.0 || lightNdc.z >= 1.0 ||
        any(lessThan(shadowUV, vec2(0.0))) ||
        any(greaterThan(shadowUV, vec2(1.0)))) {
        return 1.0;
    }

    float normalSlope = 1.0 - max(dot(normal, surfaceToLight), 0.0);
    float bias = directionalShadow.settings.z
               + directionalShadow.settings.w * normalSlope;
    float texelSize = directionalShadow.settings.y;
    float visibility = 0.0;
    float sampleCount = 0.0;
    int filterRadius = int(clamp(
        directionalShadow.filterSettings.x, 0.0, 3.0));
    for (int y = -filterRadius; y <= filterRadius; ++y) {
        for (int x = -filterRadius; x <= filterRadius; ++x) {
            visibility += texture(
                directionalShadowMap,
                vec3(shadowUV + vec2(x, y) * texelSize,
                     lightNdc.z - bias));
            sampleCount += 1.0;
        }
    }
    visibility /= sampleCount;
    return mix(1.0, visibility,
               clamp(directionalShadow.filterSettings.y, 0.0, 1.0));
}

float calculateSpotShadow(SpotLight light, vec3 worldPosition,
                          vec3 normal, vec3 surfaceToLight) {
    int shadowSlot = int(round(light.shadowSettings.y));
    int shadowCount = int(round(spotShadow.settings.x));
    if (light.shadowSettings.x < 0.5 || shadowSlot < 0 ||
        shadowSlot >= shadowCount || shadowSlot >= 8) {
        return 1.0;
    }

    vec4 lightClip = spotShadow.viewProjections[shadowSlot]
                   * vec4(worldPosition, 1.0);
    if (lightClip.w <= 0.0) {
        return 1.0;
    }

    vec3 lightNdc = lightClip.xyz / lightClip.w;
    vec2 shadowUV = lightNdc.xy * 0.5 + 0.5;
    if (lightNdc.z <= 0.0 || lightNdc.z >= 1.0 ||
        any(lessThan(shadowUV, vec2(0.0))) ||
        any(greaterThan(shadowUV, vec2(1.0)))) {
        return 1.0;
    }

    float normalSlope = 1.0 - max(dot(normal, surfaceToLight), 0.0);
    float bias = light.shadowSettings.z
               + light.shadowSettings.w * normalSlope;
    float visibility = 0.0;
    float sampleCount = 0.0;
    int filterRadius = int(clamp(
        light.shadowFilterSettings.x, 0.0, 3.0));
    for (int y = -filterRadius; y <= filterRadius; ++y) {
        for (int x = -filterRadius; x <= filterRadius; ++x) {
            visibility += texture(
                spotShadowMaps,
                vec4(shadowUV + vec2(x, y) * spotShadow.settings.y,
                     float(shadowSlot), lightNdc.z - bias));
            sampleCount += 1.0;
        }
    }
    visibility /= sampleCount;
    return mix(1.0, visibility,
               clamp(light.shadowFilterSettings.y, 0.0, 1.0));
}

float calculatePointShadow(PointLight light, vec3 worldPosition,
                           vec3 normal, vec3 surfaceToLight) {
    int shadowSlot = int(round(light.shadowSettings.y));
    int shadowCount = int(round(pointShadow.settings.x));
    if (light.shadowSettings.x < 0.5 || shadowSlot < 0 ||
        shadowSlot >= shadowCount || shadowSlot >= 4) {
        return 1.0;
    }

    vec3 lightToSurface = worldPosition - light.positionRange.xyz;
    float majorDistance = max(max(abs(lightToSurface.x),
                                  abs(lightToSurface.y)),
                              abs(lightToSurface.z));
    float nearPlane = pointShadow.settings.z;
    float farPlane = light.positionRange.w;
    if (majorDistance <= nearPlane || farPlane <= nearPlane) {
        return 1.0;
    }

    float referenceDepth = farPlane / (farPlane - nearPlane)
                         - (farPlane * nearPlane) /
                           ((farPlane - nearPlane) * majorDistance);
    float normalSlope = 1.0 - max(dot(normal, surfaceToLight), 0.0);
    referenceDepth -= light.shadowSettings.z
                    + light.shadowSettings.w * normalSlope;

    vec3 sampleDirection = normalize(lightToSurface);
    vec3 helper = abs(sampleDirection.y) < 0.99
                ? vec3(0.0, 1.0, 0.0)
                : vec3(1.0, 0.0, 0.0);
    vec3 tangent = normalize(cross(helper, sampleDirection));
    vec3 bitangent = cross(sampleDirection, tangent);
    float texelAngle = 2.0 * pointShadow.settings.y;
    int filterRadius = int(clamp(
        light.shadowFilterSettings.x, 0.0, 3.0));
    float visibility = 0.0;
    float sampleCount = 0.0;
    for (int y = -filterRadius; y <= filterRadius; ++y) {
        for (int x = -filterRadius; x <= filterRadius; ++x) {
            vec3 offsetDirection = normalize(
                sampleDirection +
                (tangent * float(x) + bitangent * float(y)) * texelAngle);
            visibility += texture(
                pointShadowMaps,
                vec4(offsetDirection, float(shadowSlot)), referenceDepth);
            sampleCount += 1.0;
        }
    }
    visibility /= sampleCount;
    return mix(1.0, visibility,
               clamp(light.shadowFilterSettings.y, 0.0, 1.0));
}

vec3 evaluateDirectLight(
    vec3 albedo,
    float metallic,
    float roughness,
    vec3 normal,
    vec3 viewDirection,
    vec3 surfaceToLight,
    vec3 radiance) {
    float normalDotLight = max(dot(normal, surfaceToLight), 0.0);
    float normalDotView = max(dot(normal, viewDirection), 0.0);
    if (normalDotLight <= 0.0 || normalDotView <= 0.0) {
        return vec3(0.0);
    }

    vec3 halfVector = normalize(viewDirection + surfaceToLight);
    vec3 baseReflectance = mix(vec3(0.02), albedo, metallic);
    float distribution =
        distributionGGX(normal, halfVector, roughness);
    float geometry = geometrySchlickGGX(normalDotView, roughness)
                   * geometrySchlickGGX(normalDotLight, roughness);
    vec3 fresnel = fresnelSchlick(
        max(dot(halfVector, viewDirection), 0.0), baseReflectance);
    vec3 specular = distribution * geometry * fresnel /
                    max(4.0 * normalDotView * normalDotLight, 0.001);

    // Water is a dielectric interface, not a conventionally diffuse painted
    // surface. Keep direct reflected light in the light's own color; the water
    // tint is applied separately as body/ambient color below. This prevents a
    // blue water tint from turning an orange reflection green or brown.
    return specular * radiance * normalDotLight;
}

void main() {
    MaterialData material = materials[objectData.metadata.y];
    outEntityID = objectData.metadata.x;
    vec4 waterColor = uintBitsToFloat(material.parameters[WATER_COLOR_SLOT]);
    float metallic = clamp(
        uintBitsToFloat(material.parameters[METALLIC_SLOT].x), 0.0, 1.0);
    float roughness = clamp(
        uintBitsToFloat(material.parameters[ROUGHNESS_SLOT].x), 0.02, 1.0);

    vec2 rippleSlope = calculateRippleSlope(material);
    vec3 detailedNormal = normalize(
        normalize(inWorldNormal) + vec3(-rippleSlope.x, 0.0, -rippleSlope.y));

    vec3 albedo = waterColor.rgb * objectData.color.rgb;
    vec3 viewDirection = normalize(
        frameData.cameraPositionTime.xyz - inWorldPosition);
    float normalView = clamp(dot(detailedNormal, viewDirection), 0.0, 1.0);

    vec3 lighting = albedo * frameData.lightingSettings.x;

    if (frameData.lightingSettings.y > 0.5) {
        vec3 surfaceToLight =
            normalize(-frameData.directionalLightDirection.xyz);
        vec3 radiance = frameData.directionalLightColorIntensity.rgb
                      * frameData.directionalLightColorIntensity.a;
        float shadow = calculateDirectionalShadow(
            inWorldPosition, detailedNormal, surfaceToLight);
        lighting += shadow * evaluateDirectLight(
            albedo, metallic, roughness, detailedNormal, viewDirection,
            surfaceToLight, radiance);
    }

    uvec2 tile = min(
        uvec2(gl_FragCoord.xy) / 16u,
        frameData.lightCounts.zw - uvec2(1u));
    uint tileIndex = tile.y * frameData.lightCounts.z + tile.x;

    uint pointLightCount = tilePointLightCounts[tileIndex];
    uint pointLightOffset = tileIndex * MAX_POINT_LIGHTS_PER_TILE;
    for (uint i = 0u; i < pointLightCount; ++i) {
        PointLight light =
            pointLights[tilePointLightIndices[pointLightOffset + i]];
        vec3 toLight = light.positionRange.xyz - inWorldPosition;
        float distanceSquared = dot(toLight, toLight);
        vec3 surfaceToLight =
            toLight * inversesqrt(max(distanceSquared, 0.0001));
        float attenuation = calculateRangeAttenuation(
            distanceSquared, light.positionRange.w, light.shape.x);
        vec3 radiance = light.colorIntensity.rgb
                      * light.colorIntensity.a * attenuation;
        float shadow = calculatePointShadow(
            light, inWorldPosition, detailedNormal, surfaceToLight);
        lighting += shadow * evaluateDirectLight(
            albedo, metallic, roughness, detailedNormal, viewDirection,
            surfaceToLight, radiance);
    }

    uint spotLightCount = tileSpotLightCounts[tileIndex];
    uint spotLightOffset = tileIndex * MAX_SPOT_LIGHTS_PER_TILE;
    for (uint i = 0u; i < spotLightCount; ++i) {
        SpotLight light =
            spotLights[tileSpotLightIndices[spotLightOffset + i]];
        vec3 toLight = light.positionRange.xyz - inWorldPosition;
        float distanceSquared = dot(toLight, toLight);
        vec3 surfaceToLight =
            toLight * inversesqrt(max(distanceSquared, 0.0001));
        float coneCos = dot(
            normalize(light.directionInnerConeCos.xyz), -surfaceToLight);
        float coneCosRange = max(
            light.directionInnerConeCos.w - light.outerConeCos.x, 0.0001);
        float coneFactor = clamp(
            (coneCos - light.outerConeCos.x) / coneCosRange, 0.0, 1.0);
        float coneAttenuation = pow(
            coneFactor, max(light.outerConeCos.y, 0.0001));
        float attenuation = calculateRangeAttenuation(
            distanceSquared, light.positionRange.w, light.outerConeCos.z)
                          * coneAttenuation;
        vec3 radiance = light.colorIntensity.rgb
                      * light.colorIntensity.a * attenuation;
        float shadow = calculateSpotShadow(
            light, inWorldPosition, detailedNormal, surfaceToLight);
        lighting += shadow * evaluateDirectLight(
            albedo, metallic, roughness, detailedNormal, viewDirection,
            surfaceToLight, radiance);
    }

    // Until refraction is introduced, retain a small Fresnel sky tint so the
    // transparent surface remains readable where direct lighting is weak.
    vec3 fresnel = fresnelSchlick(normalView, vec3(0.02));
    vec3 reflectedTint = vec3(0.20, 0.38, 0.58);
    vec3 color = mix(
        lighting, reflectedTint,
        clamp(max(max(fresnel.r, fresnel.g), fresnel.b)
              * (1.0 - 0.65 * roughness), 0.0, 1.0));

    float opacity = clamp(loadFloat(material, OPACITY_SLOT), 0.0, 1.0)
                  * waterColor.a * objectData.color.a;
    outColor = vec4(color, opacity);
}
