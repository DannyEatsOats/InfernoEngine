#include "Inferno/Core/Log.h"
#include "Inferno/Core/Memory.h"
#include "glm/geometric.hpp"
#include <filesystem>
#include <limits>
#include <pch.h>
#include <stdexcept>
#include <vector>

#define TINYOBJLOADER_IMPLEMENTATION
#include <tiny_obj_loader.h>

#include "Inferno/Resource/Resource.h"
#include "Mesh.h"

namespace Inferno {

Mesh::Mesh(Mesh &&other)
    : Resource(std::move(other)), m_Context(other.m_Context),
      m_VertexBuffer(std::move(other.m_VertexBuffer)),
      m_IndexBuffer(std::move(other.m_IndexBuffer)),
      m_BoundingBox(std::move(other.m_BoundingBox)),
      m_VertexCount(other.m_VertexCount), m_IndexCount(other.m_IndexCount) {
  other.m_Context = nullptr;
  other.m_VertexCount = 0;
  other.m_IndexCount = 0;
}

Mesh &Mesh::operator=(Mesh &&other) {
  if (this == &other) {
    return *this;
  }

  CleanUp();

  Resource::operator=(std::move(other));
  m_Context = other.m_Context;
  m_VertexBuffer = std::move(other.m_VertexBuffer);
  m_IndexBuffer = std::move(other.m_IndexBuffer);
  m_BoundingBox = std::move(other.m_BoundingBox);
  m_VertexCount = other.m_VertexCount;
  m_IndexCount = other.m_IndexCount;

  other.m_VertexCount = 0;
  other.m_IndexCount = 0;

  return *this;
}

bool Mesh::DoLoad() {
  std::string filePath = "assets/models/" + GetID() + ".obj";

  MeshData meshData;
  if (!LoadMeshData(filePath, meshData)) {
    return false;
  }

  return Upload(meshData);
}

bool Mesh::DoUnLoad() {
  if (IsLoaded()) {
    CleanUp();
  }

  return true;
}

bool Mesh::LoadMeshData(std::string &filePath, MeshData &meshData) {
  std::filesystem::path exePath =
      std::filesystem::canonical("/proc/self/exe").parent_path();
  std::filesystem::path fullPath = exePath / filePath;

  tinyobj::attrib_t attrib;
  std::vector<tinyobj::shape_t> shapes;
  std::vector<tinyobj::material_t> materials;
  std::string warn, err;

  if (!tinyobj::LoadObj(&attrib, &shapes, &materials, &warn, &err,
                        fullPath.string().c_str())) {
    throw std::runtime_error("OBJ LOADING ERROR: " + warn + " " + err);
  }

  std::unordered_map<MeshVertex, uint32_t> uniqueVertices{};
  glm::vec3 boundsMin(std::numeric_limits<float>::max());
  glm::vec3 boundsMax(std::numeric_limits<float>::lowest());

  for (const auto &shape : shapes) {
    for (const auto &index : shape.mesh.indices) {
      MeshVertex vertex{};

      float X = attrib.vertices[3 * index.vertex_index + 0];
      float Y = attrib.vertices[3 * index.vertex_index + 1];
      float Z = attrib.vertices[3 * index.vertex_index + 2];

      vertex.Position = {X, Y, Z};

      if (!attrib.normals.empty() && index.normal_index >= 0) {
        float nX = attrib.normals[3 * index.normal_index + 0];
        float nY = attrib.normals[3 * index.normal_index + 1];
        float nZ = attrib.normals[3 * index.normal_index + 2];

        vertex.Normal = glm::normalize(glm::vec3(nX, nY, nZ));

      } else {
        vertex.Normal = {0.0f, 1.0f, 0.0f};
      }
      vertex.Color = {0.5f, 0.5f, 0.5f};

      if (!attrib.texcoords.empty() && index.texcoord_index >= 0) {
        vertex.TexCoord = {
            attrib.texcoords[2 * index.texcoord_index + 0],
            1.0f - attrib.texcoords[2 * index.texcoord_index + 1],
        };
      } else {
        vertex.TexCoord = {0.0f, 0.0f};
      }
      vertex.Color = {1.0f, 1.0f, 1.0f};

      auto [it, inserted] = uniqueVertices.insert(
          {vertex, static_cast<uint32_t>(meshData.Vertices.size())});

      if (inserted) {
        meshData.Vertices.push_back(vertex);
        boundsMin = glm::min(boundsMin, vertex.Position);
        boundsMax = glm::max(boundsMax, vertex.Position);
      }

      meshData.Indices.push_back(it->second);
    }
  }

  if (meshData.Vertices.empty() || meshData.Indices.empty()) {
    return false;
  }

  meshData.Bounds = BoundingBox(boundsMin, boundsMax);

  INFERNO_LOG_INFO("Mesh {} VERTEX COUNT: {}", filePath,
                   meshData.Vertices.size());

  return true;
}

bool Mesh::Upload(const MeshData &meshData) {
  if (!m_Context || meshData.Vertices.empty() || meshData.Indices.empty()) {
    return false;
  }

  m_VertexCount = static_cast<uint32_t>(meshData.Vertices.size());
  m_IndexCount = static_cast<uint32_t>(meshData.Indices.size());

  m_VertexBuffer = MakeScope<VertexBuffer<MeshVertex>>(
      m_Context, sizeof(MeshVertex) * m_VertexCount);
  m_VertexBuffer->SetLayout(MeshVertex::GetLayout());

  m_IndexBuffer = MakeScope<IndexBuffer>(
      m_Context, sizeof(uint32_t) * m_IndexCount, VK_INDEX_TYPE_UINT32);

  m_VertexBuffer->Upload(meshData.Vertices.data());
  m_IndexBuffer->Upload(meshData.Indices.data());
  m_BoundingBox = MakeScope<BoundingBox>(meshData.Bounds);

  m_Loaded = true;
  return true;
}
} // namespace Inferno
