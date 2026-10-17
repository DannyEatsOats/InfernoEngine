#pragma once

#include <cstdint>

namespace Inferno {

enum class PrimitiveMeshType : uint8_t {
  Cube,
  Plane,
  UVSphere,
};

struct PrimitiveMeshDescription {
  PrimitiveMeshType Type = PrimitiveMeshType::Cube;
  uint32_t PlaneSegmentsX = 1;
  uint32_t PlaneSegmentsZ = 1;
  uint32_t SphereSegments = 32;
  uint32_t SphereRings = 16;
};

} // namespace Inferno
