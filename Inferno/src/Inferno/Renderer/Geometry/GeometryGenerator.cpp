#include "GeometryGenerator.h"
#include <algorithm>
#include <cmath>
#include <pch.h>
#include <utility>
#include <vector>

#include "Inferno/Renderer/MeshData.h"
#include "glm/gtc/constants.hpp"

namespace Inferno {
MeshData GeometryGenerator::GenerateCube() {
  std::vector<MeshVertex> vertices = {
      // Front Face
      {{-0.5f, -0.5f, -0.5f},
       {0.0f, 0.0f, -1.0f},
       {1.0f, 1.0f, 1.0f},
       {0.0f, 1.0f}},

      {{0.5f, -0.5f, -0.5f},
       {0.0f, 0.0f, -1.0f},
       {1.0f, 1.0f, 1.0f},
       {1.0f, 1.0f}},

      {{0.5f, 0.5f, -0.5f},
       {0.0f, 0.0f, -1.0f},
       {1.0f, 1.0f, 1.0f},
       {1.0f, 0.0f}},

      {{-0.5f, 0.5f, -0.5f},
       {0.0f, 0.0f, -1.0f},
       {1.0f, 1.0f, 1.0f},
       {0.0f, 0.0f}},

      // Back face
      {{0.5f, -0.5f, 0.5f},
       {0.0f, 0.0f, 1.0f},
       {1.0f, 1.0f, 1.0f},
       {0.0f, 1.0f}},

      {{-0.5f, -0.5f, 0.5f},
       {0.0f, 0.0f, 1.0f},
       {1.0f, 1.0f, 1.0f},
       {1.0f, 1.0f}},

      {{-0.5f, 0.5f, 0.5f},
       {0.0f, 0.0f, 1.0f},
       {1.0f, 1.0f, 1.0f},
       {1.0f, 0.0f}},

      {{0.5f, 0.5f, 0.5f},
       {0.0f, 0.0f, 1.0f},
       {1.0f, 1.0f, 1.0f},
       {0.0f, 0.0f}},

      // Left face
      {{-0.5f, -0.5f, 0.5f},
       {-1.0f, 0.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {0.0f, 1.0f}},

      {{-0.5f, -0.5f, -0.5f},
       {-1.0f, 0.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {1.0f, 1.0f}},

      {{-0.5f, 0.5f, -0.5f},
       {-1.0f, 0.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {1.0f, 0.0f}},

      {{-0.5f, 0.5f, 0.5f},
       {-1.0f, 0.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {0.0f, 0.0f}},

      // Right face
      {{0.5f, -0.5f, -0.5f},
       {1.0f, 0.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {0.0f, 1.0f}},

      {{0.5f, -0.5f, 0.5f},
       {1.0f, 0.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {1.0f, 1.0f}},

      {{0.5f, 0.5f, 0.5f},
       {1.0f, 0.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {1.0f, 0.0f}},

      {{0.5f, 0.5f, -0.5f},
       {1.0f, 0.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {0.0f, 0.0f}},

      // Top face
      {{-0.5f, 0.5f, -0.5f},
       {0.0f, 1.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {0.0f, 1.0f}},

      {{0.5f, 0.5f, -0.5f},
       {0.0f, 1.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {1.0f, 1.0f}},

      {{0.5f, 0.5f, 0.5f},
       {0.0f, 1.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {1.0f, 0.0f}},

      {{-0.5f, 0.5f, 0.5f},
       {0.0f, 1.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {0.0f, 0.0f}},

      // Bottom face
      {{-0.5f, -0.5f, -0.5f},
       {0.0f, -1.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {0.0f, 1.0f}},

      {{-0.5f, -0.5f, 0.5f},
       {0.0f, -1.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {1.0f, 1.0f}},

      {{0.5f, -0.5f, 0.5f},
       {0.0f, -1.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {1.0f, 0.0f}},

      {{0.5f, -0.5f, -0.5f},
       {0.0f, -1.0f, 0.0f},
       {1.0f, 1.0f, 1.0f},
       {0.0f, 0.0f}},
  };

  std::vector<uint32_t> indices = {
      0,  2,  1,  0,  3,  2,  // Front Face
      4,  6,  5,  4,  7,  6,  // Back Face
      8,  10, 9,  8,  11, 10, // Left face
      12, 14, 13, 12, 15, 14, // Right Face
      16, 18, 17, 16, 19, 18, // Top face
      20, 22, 21, 20, 23, 22  // Bottom face
  };

  return {
      .Vertices = std::move(vertices),
      .Indices = std::move(indices),
      .Bounds = BoundingBox(glm::vec3(-0.5f), glm::vec3(0.5f)),
  };
}

MeshData GeometryGenerator::GeneratePlane(uint32_t segmentsX,
                                          uint32_t segmentsZ) {
  segmentsX = std::max(segmentsX, 1u);
  segmentsZ = std::max(segmentsZ, 1u);

  const uint32_t verticesX = segmentsX + 1;
  const uint32_t verticesZ = segmentsZ + 1;

  std::vector<MeshVertex> vertices;
  vertices.reserve(static_cast<size_t>(verticesX) * verticesZ);

  for (uint32_t z = 0; z < verticesZ; ++z) {
    const float v = static_cast<float>(z) / static_cast<float>(segmentsZ);

    for (uint32_t x = 0; x < verticesX; ++x) {
      const float u = static_cast<float>(x) / static_cast<float>(segmentsX);

      vertices.push_back({
          .Position = glm::vec3(u - 0.5f, 0.0f, v - 0.5f),
          .Normal = glm::vec3(0.0f, 1.0f, 0.0f),
          .Color = glm::vec3(1.0f),
          .TexCoord = glm::vec2(u, 1.0f - v),
      });
    }
  }

  std::vector<uint32_t> indices;
  indices.reserve(static_cast<size_t>(segmentsX) * segmentsZ * 6);

  for (uint32_t z = 0; z < segmentsZ; ++z) {
    for (uint32_t x = 0; x < segmentsX; ++x) {
      const uint32_t topLeft = z * verticesX + x;
      const uint32_t topRight = topLeft + 1;
      const uint32_t bottomLeft = topLeft + verticesX;
      const uint32_t bottomRight = bottomLeft + 1;

      indices.push_back(topLeft);
      indices.push_back(bottomLeft);
      indices.push_back(topRight);

      indices.push_back(topRight);
      indices.push_back(bottomLeft);
      indices.push_back(bottomRight);
    }
  }

  return {
      .Vertices = std::move(vertices),
      .Indices = std::move(indices),
      .Bounds = BoundingBox(glm::vec3(-0.5f, 0.0f, -0.5f),
                            glm::vec3(0.5f, 0.0f, 0.5f)),
  };
}

MeshData GeometryGenerator::GenerateUVSphere(uint32_t segments,
                                             uint32_t rings) {
  segments = std::max(segments, 3u);
  rings = std::max(rings, 2u);

  constexpr float radius = 0.5f;
  constexpr float pi = glm::pi<float>();
  constexpr float twoPi = glm::two_pi<float>();

  const uint32_t verticesPerRing = segments + 1;

  std::vector<MeshVertex> vertices;
  vertices.reserve(static_cast<size_t>(rings + 1) * verticesPerRing);

  for (uint32_t ring = 0; ring <= rings; ++ring) {
    const float v = static_cast<float>(ring) / static_cast<float>(rings);
    const float polarAngle = v * pi;
    const float ringRadius = std::sin(polarAngle);
    const float y = std::cos(polarAngle);

    for (uint32_t segment = 0; segment <= segments; ++segment) {
      const float u =
          static_cast<float>(segment) / static_cast<float>(segments);
      const float azimuth = u * twoPi;
      const glm::vec3 normal = {
          ringRadius * std::cos(azimuth),
          y,
          ringRadius * std::sin(azimuth),
      };

      vertices.push_back({
          .Position = normal * radius,
          .Normal = normal,
          .Color = glm::vec3(1.0f),
          .TexCoord = glm::vec2(u, 1.0f - v),
      });
    }
  }

  std::vector<uint32_t> indices;
  indices.reserve(static_cast<size_t>(segments) * (rings - 1) * 6);

  for (uint32_t ring = 0; ring < rings; ++ring) {
    for (uint32_t segment = 0; segment < segments; ++segment) {
      const uint32_t topLeft = ring * verticesPerRing + segment;
      const uint32_t topRight = topLeft + 1;
      const uint32_t bottomLeft = topLeft + verticesPerRing;
      const uint32_t bottomRight = bottomLeft + 1;

      if (ring == 0) {
        indices.push_back(topLeft);
        indices.push_back(bottomRight);
        indices.push_back(bottomLeft);
      } else if (ring == rings - 1) {
        indices.push_back(topLeft);
        indices.push_back(topRight);
        indices.push_back(bottomLeft);
      } else {
        indices.push_back(topLeft);
        indices.push_back(topRight);
        indices.push_back(bottomLeft);

        indices.push_back(topRight);
        indices.push_back(bottomRight);
        indices.push_back(bottomLeft);
      }
    }
  }

  return {
      .Vertices = std::move(vertices),
      .Indices = std::move(indices),
      .Bounds = BoundingBox(glm::vec3(-radius), glm::vec3(radius)),
  };
}
} // namespace Inferno
