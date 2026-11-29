#version 450

layout(location = 0) in vec2 inTexCoord;
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform sampler2D albedoMetallicTexture;
layout(set = 0, binding = 1) uniform sampler2D normalRoughnessTexture;
layout(set = 0, binding = 2) uniform sampler2D depthTexture;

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

layout(std430, set = 0, binding = 4) readonly buffer PointLightBuffer {
    PointLight pointLights[];
};

layout(std430, set = 0, binding = 5) readonly buffer SpotLightBuffer {
    SpotLight spotLights[];
};

layout(std430, set = 0, binding = 6) readonly buffer TilePointLightCountBuffer {
    uint tilePointLightCounts[];
};

layout(std430, set = 0, binding = 7) readonly buffer TilePointLightIndexBuffer {
    uint tilePointLightIndices[];
};

layout(std430, set = 0, binding = 8) readonly buffer TileSpotLightCountBuffer {
    uint tileSpotLightCounts[];
};

layout(std430, set = 0, binding = 9) readonly buffer TileSpotLightIndexBuffer {
    uint tileSpotLightIndices[];
};

layout(std140, set = 0, binding = 10) uniform DirectionalShadowData {
    mat4 viewProjection;
    vec4 settings;
    vec4 filterSettings;
} directionalShadow;

layout(set = 0, binding = 11) uniform sampler2DShadow directionalShadowMap;

layout(std140, set = 0, binding = 12) uniform SpotShadowData {
    mat4 viewProjections[8];
    vec4 settings;
} spotShadow;

layout(set = 0, binding = 13) uniform sampler2DArrayShadow spotShadowMaps;

layout(std140, set = 0, binding = 14) uniform PointShadowData {
    vec4 settings;
} pointShadow;

layout(set = 0, binding = 15) uniform samplerCubeArrayShadow pointShadowMaps;

layout(push_constant) uniform Constants {
    mat4 inverseViewProjection;
    vec4 lightDirection;
    vec4 lightColorIntensity;
    vec4 settings;
    uvec4 lightCounts;
    vec4 cameraPosition;
} push;

const float PI = 3.14159265359;

vec3 ReconstructWorldPosition(float depth) {
    vec2 ndc = inTexCoord * 2.0 - 1.0;
    vec4 worldPosition =
        push.inverseViewProjection * vec4(ndc, depth, 1.0);
    return worldPosition.xyz / worldPosition.w;
}

float CalculateRangeAttenuation(
    float distanceSquared, float range, float sourceRadius) {
    if (range <= 0.0)
        return 0.0;

    float normalizedDistanceSquared = distanceSquared / (range * range);
    float rangeFade = clamp(
        1.0 - normalizedDistanceSquared * normalizedDistanceSquared,
        0.0, 1.0);
    float minimumDistanceSquared = max(
        sourceRadius * sourceRadius, 0.0001);
    return (rangeFade * rangeFade) /
           max(distanceSquared, minimumDistanceSquared);
}

float DistributionGGX(vec3 normal, vec3 halfVector, float roughness) {
    float alpha = roughness * roughness;
    float alphaSquared = alpha * alpha;
    float normalDotHalf = max(dot(normal, halfVector), 0.0);
    float normalDotHalfSquared = normalDotHalf * normalDotHalf;

    float denominator =
        normalDotHalfSquared * (alphaSquared - 1.0) + 1.0;
    return alphaSquared /
           max(PI * denominator * denominator, 0.000001);
}

float GeometrySchlickGGX(float normalDotDirection, float roughness) {
    float adjustedRoughness = roughness + 1.0;
    float k = (adjustedRoughness * adjustedRoughness) / 8.0;
    return normalDotDirection /
           max(normalDotDirection * (1.0 - k) + k, 0.000001);
}

float GeometrySmith(vec3 normal, vec3 viewDirection, vec3 lightDirection,
                    float roughness) {
    float normalDotView = max(dot(normal, viewDirection), 0.0);
    float normalDotLight = max(dot(normal, lightDirection), 0.0);
    return GeometrySchlickGGX(normalDotView, roughness) *
           GeometrySchlickGGX(normalDotLight, roughness);
}

vec3 FresnelSchlick(float cosine, vec3 baseReflectance) {
    float fresnelFactor = pow(clamp(1.0 - cosine, 0.0, 1.0), 5.0);
    return baseReflectance + (1.0 - baseReflectance) * fresnelFactor;
}

float CalculateDirectionalShadow(
    vec3 worldPosition, vec3 normal, vec3 surfaceToLight) {
    if (directionalShadow.settings.x < 0.5)
        return 1.0;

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

float CalculateSpotShadow(SpotLight light, vec3 worldPosition,
                          vec3 normal, vec3 surfaceToLight) {
    int shadowSlot = int(round(light.shadowSettings.y));
    int shadowCount = int(round(spotShadow.settings.x));
    if (light.shadowSettings.x < 0.5 || shadowSlot < 0 ||
        shadowSlot >= shadowCount || shadowSlot >= 8) {
        return 1.0;
    }

    vec4 lightClip = spotShadow.viewProjections[shadowSlot]
                   * vec4(worldPosition, 1.0);
    if (lightClip.w <= 0.0)
        return 1.0;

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

float CalculatePointShadow(PointLight light, vec3 worldPosition,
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
    if (majorDistance <= nearPlane || farPlane <= nearPlane)
        return 1.0;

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

vec3 EvaluateDirectLight(vec3 albedo, float metallic, float roughness,
                         vec3 normal, vec3 viewDirection,
                         vec3 lightDirection, vec3 radiance) {
    float normalDotLight = max(dot(normal, lightDirection), 0.0);
    float normalDotView = max(dot(normal, viewDirection), 0.0);
    if (normalDotLight <= 0.0 || normalDotView <= 0.0)
        return vec3(0.0);

    vec3 halfVector = normalize(viewDirection + lightDirection);
    vec3 baseReflectance = mix(vec3(0.04), albedo, metallic);

    float distribution =
        DistributionGGX(normal, halfVector, roughness);
    float geometry = GeometrySmith(normal, viewDirection, lightDirection,
                                   roughness);
    vec3 fresnel = FresnelSchlick(
        max(dot(halfVector, viewDirection), 0.0), baseReflectance);

    vec3 specularNumerator = distribution * geometry * fresnel;
    float specularDenominator =
        max(4.0 * normalDotView * normalDotLight, 0.001);
    vec3 specular = specularNumerator / specularDenominator;

    vec3 specularWeight = fresnel;
    vec3 diffuseWeight = (vec3(1.0) - specularWeight) * (1.0 - metallic);
    vec3 diffuse = diffuseWeight * albedo / PI;

    return (diffuse + specular) * radiance * normalDotLight;
}

void main() {
    float depth = texture(depthTexture, inTexCoord).r;
    const vec3 sceneClearColor = vec3(0.14);

    if (depth >= 1.0 - 0.000001) {
        outColor = vec4(sceneClearColor, 1.0);
        return;
    }

    vec4 albedoMetallic = texture(albedoMetallicTexture, inTexCoord);
    vec4 normalRoughness = texture(normalRoughnessTexture, inTexCoord);
    vec3 worldPosition = ReconstructWorldPosition(depth);

    if (any(isnan(worldPosition)) || any(isinf(worldPosition))) {
        outColor = vec4(sceneClearColor, 1.0);
        return;
    }

    vec3 albedo = albedoMetallic.rgb;
    vec3 normal = normalize(normalRoughness.xyz);
    float metallic = clamp(albedoMetallic.a, 0.0, 1.0);
    float roughness = clamp(normalRoughness.a, 0.04, 1.0);
    vec3 toCamera = push.cameraPosition.xyz - worldPosition;
    vec3 viewDirection =
        toCamera * inversesqrt(max(dot(toCamera, toCamera), 0.0001));
    float ambientIntensity = push.settings.x;
    bool hasDirectionalLight = push.settings.y > 0.5;

    vec3 lighting = albedo * ambientIntensity;

    if (hasDirectionalLight) {
        vec3 surfaceToLight = normalize(-push.lightDirection.xyz);
        vec3 radiance =
            push.lightColorIntensity.rgb * push.lightColorIntensity.a;
        float shadow = CalculateDirectionalShadow(
            worldPosition, normal, surfaceToLight);
        lighting += shadow * EvaluateDirectLight(
            albedo, metallic, roughness, normal, viewDirection,
            surfaceToLight, radiance);
    }

    const uint maxPointLightsPerTile = 128;
    uvec2 tile = min(uvec2(gl_FragCoord.xy) / 16u,
                     push.lightCounts.zw - uvec2(1u));
    uint tileIndex = tile.y * push.lightCounts.z + tile.x;
    uint tilePointLightCount = tilePointLightCounts[tileIndex];
    uint tilePointLightOffset = tileIndex * maxPointLightsPerTile;

    for (uint i = 0; i < tilePointLightCount; ++i) {
        uint lightIndex = tilePointLightIndices[tilePointLightOffset + i];
        PointLight light = pointLights[lightIndex];
        vec3 toLight = light.positionRange.xyz - worldPosition;
        float distanceSquared = dot(toLight, toLight);
        vec3 surfaceToLight =
            toLight * inversesqrt(max(distanceSquared, 0.0001));
        float attenuation = CalculateRangeAttenuation(
            distanceSquared, light.positionRange.w, light.shape.x);
        vec3 radiance = light.colorIntensity.rgb *
                        light.colorIntensity.a * attenuation;
        float shadow = CalculatePointShadow(
            light, worldPosition, normal, surfaceToLight);
        lighting += shadow * EvaluateDirectLight(
            albedo, metallic, roughness, normal, viewDirection,
            surfaceToLight, radiance);
    }

    const uint maxSpotLightsPerTile = 64;
    uint tileSpotLightCount = tileSpotLightCounts[tileIndex];
    uint tileSpotLightOffset = tileIndex * maxSpotLightsPerTile;

    for (uint i = 0; i < tileSpotLightCount; ++i) {
        uint lightIndex = tileSpotLightIndices[tileSpotLightOffset + i];
        SpotLight light = spotLights[lightIndex];
        vec3 toLight = light.positionRange.xyz - worldPosition;
        float distanceSquared = dot(toLight, toLight);
        vec3 surfaceToLight =
            toLight * inversesqrt(max(distanceSquared, 0.0001));

        vec3 lightToSurface = -surfaceToLight;
        float coneCos = dot(normalize(light.directionInnerConeCos.xyz),
                            lightToSurface);
        float coneCosRange = max(
            light.directionInnerConeCos.w - light.outerConeCos.x,
            0.0001);
        float coneFactor = clamp(
            (coneCos - light.outerConeCos.x) / coneCosRange,
            0.0,
            1.0);
        float coneFalloffExponent = max(light.outerConeCos.y, 0.0001);
        float coneAttenuation = pow(coneFactor, coneFalloffExponent);

        float rangeAttenuation = CalculateRangeAttenuation(
            distanceSquared, light.positionRange.w, light.outerConeCos.z);
        vec3 radiance = light.colorIntensity.rgb *
                        light.colorIntensity.a *
                        rangeAttenuation * coneAttenuation;
        float shadow = CalculateSpotShadow(
            light, worldPosition, normal, surfaceToLight);
        lighting += shadow * EvaluateDirectLight(
            albedo, metallic, roughness, normal, viewDirection,
            surfaceToLight, radiance);
    }

    outColor = vec4(lighting, 1.0);
}
