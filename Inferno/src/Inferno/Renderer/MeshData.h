#pragma once

#include "Inferno/Renderer/BoundingBox.h"
#include "Inferno/Renderer/Vertices.h"
#include <cstdint>
#include <vector>

namespace Inferno {

struct MeshData {
  std::vector<MeshVertex> Vertices;
  std::vector<uint32_t> Indices;
  BoundingBox Bounds{glm::vec3(0.0f), glm::vec3(0.0f)};
};

} // namespace Inferno
