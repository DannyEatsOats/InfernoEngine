#pragma once

#include "Inferno/Renderer/Material/MaterialTemplate.h"

#include <cstdint>
#include <string_view>

namespace GameContent {

inline constexpr std::string_view OceanWaterMaterialName = "OceanWater";

// These indices are part of the Game-owned water shader interface. Their
// order must match CreateOceanWaterMaterial() and the constants in water.vert
// and water.frag.
enum class OceanWaterParameter : uint32_t {
  WaterColor = 0,
  Metallic,
  Roughness,
  Steepness,
  TimeScale,
  Wave0,
  Wave1,
  Wave2,
  Wave3,
  Gravity,
  RippleSettings,
  RippleWindDirection,
  RippleSharpness,
  Opacity,
};

Inferno::MaterialTemplateDescription CreateOceanWaterMaterial();

} // namespace GameContent
