#version 450

layout(location = 0) in vec2 inTexCoord;
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform sampler2D albedoMetallicTexture;
layout(set = 0, binding = 1) uniform sampler2D normalRoughnessTexture;
layout(set = 0, binding = 2) uniform sampler2D depthTexture;

struct PointLight {
    vec4 positionRange;
    vec4 colorIntensity;
};

struct SpotLight {
    vec4 positionRange;
    vec4 directionInnerConeCos;
    vec4 colorIntensity;
    vec4 outerConeCos;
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

float CalculateRangeAttenuation(float distanceSquared, float range) {
    if (range <= 0.0)
        return 0.0;

    float normalizedDistanceSquared = distanceSquared / (range * range);
    float rangeFade = clamp(
        1.0 - normalizedDistanceSquared * normalizedDistanceSquared,
        0.0, 1.0);
    return (rangeFade * rangeFade) / max(distanceSquared, 0.01);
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
        lighting += EvaluateDirectLight(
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
            distanceSquared, light.positionRange.w);
        vec3 radiance = light.colorIntensity.rgb *
                        light.colorIntensity.a * attenuation;
        lighting += EvaluateDirectLight(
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
            distanceSquared, light.positionRange.w);
        vec3 radiance = light.colorIntensity.rgb *
                        light.colorIntensity.a *
                        rangeAttenuation * coneAttenuation;
        lighting += EvaluateDirectLight(
            albedo, metallic, roughness, normal, viewDirection,
            surfaceToLight, radiance);
    }

    outColor = vec4(lighting, 1.0);
}
