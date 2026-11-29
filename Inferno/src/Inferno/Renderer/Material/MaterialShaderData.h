#pragma once

#include "Inferno/Renderer/Material/MaterialTemplate.h"

#include <array>
#include <cstddef>
#include <cstdint>

#include <glm/glm.hpp>

namespace Inferno {

struct alignas(16) MaterialFrameData {
  glm::mat4 View;
  glm::mat4 Projection;
  glm::mat4 ViewProjection;
  glm::vec4 CameraPositionTime;
  glm::vec4 ViewportSize;
  glm::vec4 DirectionalLightDirection;
  glm::vec4 DirectionalLightColorIntensity;
  glm::vec4 LightingSettings;
  glm::uvec4 LightCounts;
};

static_assert(offsetof(MaterialFrameData, View) == 0);
static_assert(offsetof(MaterialFrameData, Projection) == 64);
static_assert(offsetof(MaterialFrameData, ViewProjection) == 128);
static_assert(offsetof(MaterialFrameData, CameraPositionTime) == 192);
static_assert(offsetof(MaterialFrameData, ViewportSize) == 208);
static_assert(offsetof(MaterialFrameData, DirectionalLightDirection) == 224);
static_assert(offsetof(MaterialFrameData, DirectionalLightColorIntensity) ==
              240);
static_assert(offsetof(MaterialFrameData, LightingSettings) == 256);
static_assert(offsetof(MaterialFrameData, LightCounts) == 272);
static_assert(sizeof(MaterialFrameData) == 288);

struct alignas(16) GPUMaterialData {
  std::array<glm::uvec4, MaterialShaderContract::MaxMaterialParameters>
      Parameters{};
};

static_assert(sizeof(GPUMaterialData) ==
              sizeof(glm::uvec4) *
                  MaterialShaderContract::MaxMaterialParameters);

struct MaterialObjectPushConstants {
  glm::mat4 Model;
  glm::vec4 Color;
  glm::uvec4 Metadata;
};

static_assert(offsetof(MaterialObjectPushConstants, Color) == 64);
static_assert(offsetof(MaterialObjectPushConstants, Metadata) == 80);
static_assert(sizeof(MaterialObjectPushConstants) == 96);

struct alignas(16) DirectionalShadowData {
  glm::mat4 ViewProjection{1.0f};
  // x: enabled, y: texel size, z: constant bias, w: slope bias
  glm::vec4 Settings{0.0f};
  // x: PCF radius, y: shadow strength
  glm::vec4 FilterSettings{0.0f};
};

static_assert(sizeof(DirectionalShadowData) == 96);

struct DirectionalShadowPushConstants {
  glm::mat4 ViewProjection;
  glm::mat4 Model;
};

static_assert(sizeof(DirectionalShadowPushConstants) == 128);

struct alignas(16) SpotShadowData {
  std::array<glm::mat4, MaterialShaderContract::MaxSpotShadowMaps>
      ViewProjections{};
  // x: active shadow count, y: inverse shadow-map resolution
  glm::vec4 Settings{0.0f};
};

static_assert(sizeof(SpotShadowData) == 528);

struct alignas(16) PointShadowData {
  // x: active shadow count, y: inverse face resolution, z: near plane
  glm::vec4 Settings{0.0f};
};

static_assert(sizeof(PointShadowData) == 16);

} // namespace Inferno
