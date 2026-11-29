#pragma once

#include <cstdint>
#include <memory>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Component.h"
#include "Inferno/Utils/DeltaTime.h"

namespace Inferno {
class Scene;

class Entity {
public:
  static constexpr uint32_t NULL_ENTITY = 0;
  using UUID = uint64_t;
  static constexpr UUID NULL_UUID = 0;

  explicit Entity(const std::string &name, Scene *scene = nullptr,
                  UUID uuid = NULL_UUID);
  ~Entity();

  const std::string &GetName() const { return m_Name; }
  uint32_t GetID() const { return m_ID; }
  UUID GetUUID() const { return m_UUID; }
  bool IsActive() const { return m_Active; }
  void SetActive(bool isActive) { m_Active = isActive; }
  Scene *GetScene() const { return m_Scene; }

  void Initialize();
  void Update(DeltaTime deltTime);
  void Render();

  template <typename T, typename... Args> T *AddComponent(Args &&...args) {
    static_assert(std::is_base_of<Component, T>::value,
                  "AddComponent: T must derive from Component");

    size_t typeID = Component::GetTypeID<T>();

    // Return of Entity already has Component T
    auto it = m_ComponentMap.find(typeID);
    if (it != m_ComponentMap.end()) {
      return static_cast<T *>(it->second);
    }

    // Create new Component T
    auto component = std::make_unique<T>(std::forward<Args>(args)...);
    T *componentPtr = component.get();
    componentPtr->SetEntity(this);
    m_ComponentMap[typeID] = componentPtr;
    m_Components.push_back(std::move(component));

    return componentPtr;
  }

  template <typename T> T *GetComponent() {
    size_t typeID = Component::GetTypeID<T>();
    auto it = m_ComponentMap.find(typeID);
    if (it != m_ComponentMap.end()) {
      return static_cast<T *>(it->second);
    }

    return nullptr;
  }

  template <typename T> const T *GetComponent() const {
    size_t typeID = Component::GetTypeID<T>();
    auto it = m_ComponentMap.find(typeID);
    if (it != m_ComponentMap.end()) {
      return static_cast<const T *>(it->second);
    }

    return nullptr;
  }

  template <typename T> bool RemoveComponent() {
    size_t typeID = Component::GetTypeID<T>();
    auto it = m_ComponentMap.find(typeID);

    if (it != m_ComponentMap.end()) {
      Component *componentPtr = it->second;
      m_ComponentMap.erase(it);

      for (auto compIt = m_Components.begin(); compIt != m_Components.end();
           ++compIt) {
        if (compIt->get() == componentPtr) {
          componentPtr->Destroy();
          m_Components.erase(compIt);
          return true;
        }
      }
    }

    return false;
  }

  Entity *Clone(Scene *scene = nullptr) const {
    Entity *clonedEntity = new Entity(m_Name, scene, m_UUID);
    clonedEntity->m_Active = m_Active;

    for (const auto &comp : m_Components) {
      if (!comp)
        continue;

      std::unique_ptr<Component> clonedComp = comp->Clone();
      Component *compPtr = clonedComp.get();

      compPtr->SetEntity(clonedEntity);

      size_t typeID = 0;
      for (const auto &[id, ptr] : m_ComponentMap) {
        if (ptr == comp.get()) {
          typeID = id;
          break;
        }
      }

      clonedEntity->m_ComponentMap[typeID] = compPtr;
      clonedEntity->m_Components.push_back(std::move(clonedComp));
    }

    return clonedEntity;
  }

private:
  static UUID AcquireUUID(UUID requestedUUID);

  uint32_t m_ID;
  UUID m_UUID = NULL_UUID;
  std::string m_Name;
  bool m_Active = true;
  Scene *m_Scene = nullptr;
  std::vector<std::unique_ptr<Component>> m_Components;
  std::unordered_map<size_t, Component *> m_ComponentMap;

  static uint32_t NEXT_ENTITY_ID;
  static UUID NEXT_ENTITY_UUID;
};
} // namespace Inferno
