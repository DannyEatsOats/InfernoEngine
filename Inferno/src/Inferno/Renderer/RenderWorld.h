#pragma once

#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace Inferno {

class Mesh;
class Texture;
class MaterialInstance;

struct RenderObject {
  glm::mat4 Transform{1.0f};
  glm::vec4 Color{1.0f};
  const Mesh *MeshResource = nullptr;
  Texture *TextureResource = nullptr;
  const MaterialInstance *Material = nullptr;
  uint32_t EntityID = 0;
};

struct alignas(16) DirectionalLightData {
  glm::vec4 Direction{0.0f, -1.0f, 0.0f, 0.0f};
  glm::vec4 ColorIntensity{1.0f, 1.0f, 1.0f, 1.0f};
  // x: casts shadows, y: coverage, z: constant bias, w: normal bias
  glm::vec4 ShadowSettings{1.0f, 35.0f, 0.0006f, 0.0025f};
  // x: PCF radius, y: shadow strength
  glm::vec4 ShadowFilterSettings{1.0f, 1.0f, 0.0f, 0.0f};
};

struct alignas(16) PointLightData {
  glm::vec4 PositionRange{0.0f, 0.0f, 0.0f, 10.0f};
  glm::vec4 ColorIntensity{1.0f, 1.0f, 1.0f, 1.0f};
  glm::vec4 Shape{0.1f, 0.0f, 0.0f, 0.0f};
  // x: casts shadows, y: renderer-assigned shadow slot, z: constant bias,
  // w: normal bias
  glm::vec4 ShadowSettings{0.0f, -1.0f, 0.005f, 0.02f};
  // x: PCF radius, y: shadow strength
  glm::vec4 ShadowFilterSettings{1.0f, 1.0f, 0.0f, 0.0f};
};

struct alignas(16) SpotLightData {
  glm::vec4 PositionRange{0.0f, 0.0f, 0.0f, 10.0f};
  glm::vec4 DirectionInnerConeCos{0.0f, -1.0f, 0.0f, 0.9f};
  glm::vec4 ColorIntensity{1.0f, 1.0f, 1.0f, 1.0f};
  glm::vec4 OuterConeCos{0.8f, 1.0f, 0.0f, 0.0f};
  // x: casts shadows, y: renderer-assigned shadow slot, z: constant bias,
  // w: normal bias
  glm::vec4 ShadowSettings{0.0f, -1.0f, 0.001f, 0.005f};
  // x: PCF radius, y: shadow strength
  glm::vec4 ShadowFilterSettings{1.0f, 1.0f, 0.0f, 0.0f};
};

static_assert(sizeof(DirectionalLightData) == 64);
static_assert(sizeof(PointLightData) == 80);
static_assert(sizeof(SpotLightData) == 96);

struct RenderWorld {
  // Render-domain queues are stored separately so each pass walks only the
  // objects it can render. Transparent objects will be consumed by the
  // forward transparent pass after opaque deferred lighting.
  std::vector<RenderObject> OpaqueObjects;
  std::vector<RenderObject> TransparentObjects;
  std::vector<DirectionalLightData> DirectionalLights;
  std::vector<PointLightData> PointLights;
  std::vector<SpotLightData> SpotLights;
};

} // namespace Inferno
