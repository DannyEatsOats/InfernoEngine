#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "Inferno/Core/Memory.h"
#include "Inferno/Renderer/DeviceContext.h"
#include "Inferno/Renderer/Mesh.h"
#include "Inferno/Renderer/Material/MaterialTemplateRegistry.h"
#include "Inferno/Renderer/PrimitiveMesh.h"
#include "Inferno/Renderer/Shader.h"
#include "Inferno/Renderer/Texture.h"
#include "Inferno/Resource/Resource.h"
#include "Inferno/Renderer/Geometry/GeometryGenerator.h"

namespace Inferno {
class ResourceManager {
public:
  ResourceManager(const DeviceContext *context) : m_Context(context) {}
  ~ResourceManager() = default;

  std::weak_ptr<void> GetLifetimeToken() const { return m_LifetimeToken; }

  MaterialTemplateRegistry &GetMaterialTemplateRegistry() {
    return m_MaterialTemplateRegistry;
  }

  const MaterialTemplateRegistry &GetMaterialTemplateRegistry() const {
    return m_MaterialTemplateRegistry;
  }

  // Loading
  template <typename T, typename... Args>
  T *Load(const std::string &resourceID) {
    static_assert(std::is_base_of<Resource, T>::value,
                  "ResourceManager: T must derive from Resource");

    const std::type_index typeIdx = std::type_index(typeid(T));

    auto &typeResources = m_Resources[typeIdx];
    auto resourceIt = typeResources.find(resourceID);

    // If exists return
    if (resourceIt != typeResources.end()) {
      return std::static_pointer_cast<T>(resourceIt->second).get();
    }

    constexpr bool isRenderingResource = std::is_same_v<T, Mesh> ||
                                         std::is_same_v<T, Texture> ||
                                         std::is_same_v<T, Shader> ||
                                         std::is_same_v<T, ComputeShader>;

    Ref<T> resource = nullptr;

    if constexpr (isRenderingResource) {
      resource = MakeRef<T>(resourceID, m_Context);
    } else {
      resource = MakeRef<T>(resourceID);
    }

    // Create new Resource and try loading
    if (!resource->Load()) {
      return nullptr;
    }

    typeResources.emplace(resourceID, resource);

    return resource.get();
  }

  Mesh *LoadPrimitiveMesh(PrimitiveMeshDescription description) {
    MeshData meshData;
    std::string resourceID;

    switch (description.Type) {
    case PrimitiveMeshType::Cube:
      resourceID = "primitive://cube";
      break;
    case PrimitiveMeshType::Plane:
      description.PlaneSegmentsX =
          std::max(description.PlaneSegmentsX, 1u);
      description.PlaneSegmentsZ =
          std::max(description.PlaneSegmentsZ, 1u);
      resourceID = "primitive://plane/" +
                   std::to_string(description.PlaneSegmentsX) + "x" +
                   std::to_string(description.PlaneSegmentsZ);
      break;
    case PrimitiveMeshType::UVSphere:
      description.SphereSegments =
          std::max(description.SphereSegments, 3u);
      description.SphereRings = std::max(description.SphereRings, 2u);
      resourceID = "primitive://uv-sphere/" +
                   std::to_string(description.SphereSegments) + "x" +
                   std::to_string(description.SphereRings);
      break;
    }

    const std::type_index typeIdx = std::type_index(typeid(Mesh));
    auto &meshResources = m_Resources[typeIdx];
    auto resourceIt = meshResources.find(resourceID);
    if (resourceIt != meshResources.end()) {
      return std::static_pointer_cast<Mesh>(resourceIt->second).get();
    }

    switch (description.Type) {
    case PrimitiveMeshType::Cube:
      meshData = GeometryGenerator::GenerateCube();
      break;
    case PrimitiveMeshType::Plane:
      meshData = GeometryGenerator::GeneratePlane(
          description.PlaneSegmentsX, description.PlaneSegmentsZ);
      break;
    case PrimitiveMeshType::UVSphere:
      meshData = GeometryGenerator::GenerateUVSphere(
          description.SphereSegments, description.SphereRings);
      break;
    }

    Ref<Mesh> mesh = MakeRef<Mesh>(resourceID, m_Context);
    if (!mesh->Upload(meshData)) {
      return nullptr;
    }

    meshResources.emplace(resourceID, mesh);
    return mesh.get();
  }

  // Resolves both imported mesh IDs and persistent primitive:// IDs. Scene
  // files can therefore use the same stable resource identifier regardless of
  // how the mesh was originally created.
  Mesh *LoadMesh(const std::string &resourceID) {
    constexpr std::string_view primitivePrefix = "primitive://";
    if (!std::string_view(resourceID).starts_with(primitivePrefix))
      return Load<Mesh>(resourceID);

    const std::string_view primitive =
        std::string_view(resourceID).substr(primitivePrefix.size());
    if (primitive == "cube") {
      return LoadPrimitiveMesh({.Type = PrimitiveMeshType::Cube});
    }

    auto parseDimensions = [](std::string_view value, uint32_t &first,
                              uint32_t &second) {
      const size_t separator = value.find('x');
      if (separator == std::string_view::npos || separator == 0 ||
          separator + 1 >= value.size()) {
        return false;
      }

      const std::string_view firstText = value.substr(0, separator);
      const std::string_view secondText = value.substr(separator + 1);
      const auto firstResult = std::from_chars(
          firstText.data(), firstText.data() + firstText.size(), first);
      const auto secondResult = std::from_chars(
          secondText.data(), secondText.data() + secondText.size(), second);
      return firstResult.ec == std::errc{} &&
             firstResult.ptr == firstText.data() + firstText.size() &&
             secondResult.ec == std::errc{} &&
             secondResult.ptr == secondText.data() + secondText.size();
    };

    constexpr std::string_view planePrefix = "plane/";
    if (primitive.starts_with(planePrefix)) {
      uint32_t segmentsX = 0;
      uint32_t segmentsZ = 0;
      if (!parseDimensions(primitive.substr(planePrefix.size()), segmentsX,
                           segmentsZ) ||
          segmentsX == 0 || segmentsZ == 0) {
        return nullptr;
      }
      return LoadPrimitiveMesh({
          .Type = PrimitiveMeshType::Plane,
          .PlaneSegmentsX = segmentsX,
          .PlaneSegmentsZ = segmentsZ,
      });
    }

    constexpr std::string_view spherePrefix = "uv-sphere/";
    if (primitive.starts_with(spherePrefix)) {
      uint32_t segments = 0;
      uint32_t rings = 0;
      if (!parseDimensions(primitive.substr(spherePrefix.size()), segments,
                           rings) ||
          segments < 3 || rings < 2) {
        return nullptr;
      }
      return LoadPrimitiveMesh({
          .Type = PrimitiveMeshType::UVSphere,
          .SphereSegments = segments,
          .SphereRings = rings,
      });
    }

    return nullptr;
  }

  Texture *LoadTexture(const std::string &resourceID) {
    if (resourceID == "builtin://white")
      return GetDefaultWhiteTexture();
    if (std::string_view(resourceID).starts_with("builtin://"))
      return nullptr;
    return Load<Texture>(resourceID);
  }

  Texture *GetDefaultWhiteTexture() {
    constexpr const char *resourceID = "builtin://white";
    const std::type_index typeIdx = std::type_index(typeid(Texture));
    auto &textureResources = m_Resources[typeIdx];

    auto resourceIt = textureResources.find(resourceID);
    if (resourceIt != textureResources.end()) {
      return std::static_pointer_cast<Texture>(resourceIt->second).get();
    }

    Ref<Texture> texture = MakeRef<Texture>(resourceID, m_Context);
    constexpr std::array<uint8_t, 4> white = {255, 255, 255, 255};
    if (!texture->UploadSolidColor(white)) {
      return nullptr;
    }

    textureResources.emplace(resourceID, texture);
    return texture.get();
  }

  // Accessing
  template <typename T>
  T *GetResource(const std::string &resourceID) const {
    const std::type_index typeIdx = std::type_index(typeid(T));

    auto typeResourcesIt = m_Resources.find(typeIdx);
    if (typeResourcesIt == m_Resources.end()) {
      return nullptr;
    }

    const auto &typeResources = typeResourcesIt->second;
    auto resourceIt = typeResources.find(resourceID);

    if (resourceIt != typeResources.end()) {
      return std::static_pointer_cast<T>(resourceIt->second).get();
    }

    return nullptr;
  }

  // Validation
  template <typename T> bool HasResource(const std::string &resourceID) const {
    const std::type_index typeIdx = std::type_index(typeid(T));

    auto typeResourcesIt = m_Resources.find(typeIdx);
    if (typeResourcesIt == m_Resources.end()) {
      return false;
    }

    const auto &typeResources = typeResourcesIt->second;

    return typeResources.find(resourceID) != typeResources.end();
  }

  // Resource handle usage tracking
  template <typename T> bool RetainResource(const std::string &resourceID) {
    static_assert(std::is_base_of_v<Resource, T>,
                  "ResourceManager: T must derive from Resource");

    if (!HasResource<T>(resourceID)) {
      return false;
    }

    const std::type_index typeIdx = std::type_index(typeid(T));
    ++m_ResourceUseCounts[typeIdx][resourceID];

    auto unusedTypeIt = m_UnusedResources.find(typeIdx);
    if (unusedTypeIt != m_UnusedResources.end()) {
      unusedTypeIt->second.erase(resourceID);
      if (unusedTypeIt->second.empty()) {
        m_UnusedResources.erase(unusedTypeIt);
      }
    }

    return true;
  }

  template <typename T>
  void ReleaseResourceReference(const std::string &resourceID) {
    const std::type_index typeIdx = std::type_index(typeid(T));
    auto typeCountsIt = m_ResourceUseCounts.find(typeIdx);
    if (typeCountsIt == m_ResourceUseCounts.end()) {
      return;
    }

    auto &typeCounts = typeCountsIt->second;
    auto countIt = typeCounts.find(resourceID);
    if (countIt == typeCounts.end()) {
      return;
    }

    if (countIt->second > 1) {
      --countIt->second;
      return;
    }

    typeCounts.erase(countIt);
    if (typeCounts.empty()) {
      m_ResourceUseCounts.erase(typeCountsIt);
    }

    // Do not destroy here. The resource may still be referenced by submitted
    // GPU work, so collection must happen at an explicitly synchronized point.
    m_UnusedResources[typeIdx].insert(resourceID);
  }

  template <typename T>
  size_t GetResourceUseCount(const std::string &resourceID) const {
    const std::type_index typeIdx = std::type_index(typeid(T));
    auto typeCountsIt = m_ResourceUseCounts.find(typeIdx);
    if (typeCountsIt == m_ResourceUseCounts.end()) {
      return 0;
    }

    auto countIt = typeCountsIt->second.find(resourceID);
    return countIt != typeCountsIt->second.end() ? countIt->second : 0;
  }

  template <typename T>
  bool IsResourceUnused(const std::string &resourceID) const {
    const std::type_index typeIdx = std::type_index(typeid(T));
    auto typeUnusedIt = m_UnusedResources.find(typeIdx);
    return typeUnusedIt != m_UnusedResources.end() &&
           typeUnusedIt->second.contains(resourceID);
  }

  // The caller must guarantee that no in-flight GPU work references these
  // resources before calling this function.
  size_t CollectUnusedResources() {
    size_t collectedCount = 0;

    for (const auto &[typeIdx, unusedResourceIDs] : m_UnusedResources) {
      auto typeResourcesIt = m_Resources.find(typeIdx);
      if (typeResourcesIt == m_Resources.end()) {
        continue;
      }

      auto &typeResources = typeResourcesIt->second;
      auto typeCountsIt = m_ResourceUseCounts.find(typeIdx);

      for (const std::string &resourceID : unusedResourceIDs) {
        const bool isRetained =
            typeCountsIt != m_ResourceUseCounts.end() &&
            typeCountsIt->second.contains(resourceID);
        if (isRetained) {
          continue;
        }

        auto resourceIt = typeResources.find(resourceID);
        if (resourceIt == typeResources.end()) {
          continue;
        }

        resourceIt->second->UnLoad();
        typeResources.erase(resourceIt);
        ++collectedCount;
      }

      if (typeResources.empty()) {
        m_Resources.erase(typeResourcesIt);
      }
    }

    m_UnusedResources.clear();
    return collectedCount;
  }

  // Releasing Resources
  template <typename T> void Release(const std::string &resourceId) {
    const std::type_index typeIdx = std::type_index(typeid(T));

    auto typeResourcesIt = m_Resources.find(typeIdx);
    if (typeResourcesIt == m_Resources.end()) {
      return;
    }

    auto &typeResources = typeResourcesIt->second;
    auto resourceIt = typeResources.find(resourceId);
    if (resourceIt == typeResources.end()) {
      return;
    }

    // Live handles still resolve this resource. Destruction is deferred until
    // their use count reaches zero and the owner explicitly releases it again.
    if (GetResourceUseCount<T>(resourceId) != 0) {
      return;
    }

    resourceIt->second->UnLoad();
    typeResources.erase(resourceIt);

    auto unusedTypeIt = m_UnusedResources.find(typeIdx);
    if (unusedTypeIt != m_UnusedResources.end()) {
      unusedTypeIt->second.erase(resourceId);
      if (unusedTypeIt->second.empty()) {
        m_UnusedResources.erase(unusedTypeIt);
      }
    }

    if (typeResources.empty()) {
      m_Resources.erase(typeResourcesIt);
    }
  }

  void UnloadAll() {
    for (auto &[type, typeResources] : m_Resources) {
      for (auto &[id, resource] : typeResources) {
        resource->UnLoad();
      }
      typeResources.clear();
    }
    m_Resources.clear();
    m_ResourceUseCounts.clear();
    m_UnusedResources.clear();
  }

private:
  const DeviceContext *m_Context = nullptr;

  std::unordered_map<std::type_index,
                     std::unordered_map<std::string, Ref<Resource>>>
      m_Resources;

  std::unordered_map<std::type_index,
                     std::unordered_map<std::string, size_t>>
      m_ResourceUseCounts;

  std::unordered_map<std::type_index, std::unordered_set<std::string>>
      m_UnusedResources;

  MaterialTemplateRegistry m_MaterialTemplateRegistry;

  // Declared last so it expires before the other manager state is destroyed.
  std::shared_ptr<void> m_LifetimeToken = std::make_shared<uint8_t>(0);
};
} // namespace Inferno
