#include <pch.h>

#include "NativeScript.h"

#include "Inferno/ECS/Scene.h"

#include <cassert>

namespace Inferno {

Scene &NativeScript::GetScene() const {
  assert(m_Entity && m_Entity->GetScene());
  return *m_Entity->GetScene();
}

void NativeScript::Create(Entity *entity) {
  if (m_Created)
    return;

  m_Entity = entity;
  m_Created = true;
  OnCreate();
}

void NativeScript::Destroy() {
  if (!m_Created)
    return;

  OnDestroy();
  m_Created = false;
  m_Entity = nullptr;
}

void NativeScript::Update(DeltaTime deltaTime) {
  if (m_Created)
    OnUpdate(deltaTime);
}

} // namespace Inferno
