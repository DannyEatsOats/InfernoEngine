#pragma once

#include "Inferno/Renderer/MeshData.h"
#include <cstdint>

namespace Inferno {
class GeometryGenerator {
public:
  static MeshData GenerateCube();
  static MeshData GeneratePlane(uint32_t segmentsX = 1,
                                uint32_t segmentsZ = 1);
  static MeshData GenerateUVSphere(uint32_t segments = 32,
                                   uint32_t rings = 16);
};
} // namespace Inferno
