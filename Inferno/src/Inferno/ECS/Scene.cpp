#include "Scene.h"
#include <pch.h>
#include <tuple>
#include <utility>

namespace Inferno {
void Scene::OnUpdate(DeltaTime) {}

void Scene::UpdateComponents(DeltaTime deltaTime) {
  for (Entity *entity : m_Entities) {
    if (entity) {
      entity->Update(deltaTime);
    }
  }
}

Entity *Scene::CreateEntity(const std::string &name, Entity::UUID uuid) {
  if (uuid != Entity::NULL_UUID && FindEntity(uuid)) {
    throw std::invalid_argument(
        "Scene already contains the requested entity UUID");
  }

  auto entity = new Entity(name, this, uuid);
  std::ignore = entity->AddComponent<TransformComponent>();
  m_Entities.push_back(std::move(entity));

  return entity;
}

Entity *Scene::FindEntity(Entity::UUID uuid) const {
  if (uuid == Entity::NULL_UUID)
    return nullptr;

  for (Entity *entity : m_Entities) {
    if (entity && entity->GetUUID() == uuid)
      return entity;
  }

  return nullptr;
}
} // namespace Inferno
