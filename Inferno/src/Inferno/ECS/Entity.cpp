#include <pch.h>

#include "Entity.h"

namespace Inferno {

uint32_t Entity::NEXT_ENTITY_ID = 1;
Entity::UUID Entity::NEXT_ENTITY_UUID = 1;

Entity::Entity(const std::string &name, Scene *scene, UUID uuid)
    : m_ID(NEXT_ENTITY_ID++), m_UUID(AcquireUUID(uuid)), m_Name(name),
      m_Scene(scene) {}

Entity::UUID Entity::AcquireUUID(UUID requestedUUID) {
  if (requestedUUID == NULL_UUID) {
    return NEXT_ENTITY_UUID++;
  }

  if (requestedUUID >= NEXT_ENTITY_UUID) {
    NEXT_ENTITY_UUID = requestedUUID + 1;
  }
  return requestedUUID;
}

Entity::~Entity() {
  for (auto &component : m_Components) {
    if (component) {
      component->Destroy();
    }
  }
}

void Entity::Initialize() {
  for (size_t componentIndex = 0; componentIndex < m_Components.size();
       ++componentIndex) {
    Component *component = m_Components[componentIndex].get();
    if (component) {
      component->Initialize();
    }
  }
}

void Entity::Update(DeltaTime deltTime) {
  if (!m_Active)
    return;

  for (size_t componentIndex = 0; componentIndex < m_Components.size();
       ++componentIndex) {
    Component *component = m_Components[componentIndex].get();
    if (!component) {
      continue;
    }

    component->Initialize();
    if (component->IsActive()) {
      component->Update(deltTime);
    }
  }
}

void Entity::Render() {
  if (!m_Active)
    return;

  for (auto &component : m_Components) {
    component->Render();
  }
}
} // namespace Inferno
