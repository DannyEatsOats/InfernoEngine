#include <pch.h>

#include "NativeScriptComponent.h"

namespace Inferno {

NativeScript *NativeScriptComponent::AddScript(Scope<NativeScript> script) {
  if (!script)
    return nullptr;

  for (const Scope<NativeScript> &existing : m_Scripts) {
    if (existing && typeid(*existing) == typeid(*script))
      return existing.get();
  }

  NativeScript *scriptPointer = script.get();
  m_Scripts.push_back(std::move(script));
  if (IsActive())
    scriptPointer->Create(GetEntity());
  return scriptPointer;
}

Scope<Component> NativeScriptComponent::Clone() {
  Scope<NativeScriptComponent> clone = MakeScope<NativeScriptComponent>();
  clone->m_Scripts.reserve(m_Scripts.size());

  for (const Scope<NativeScript> &script : m_Scripts) {
    if (script)
      clone->m_Scripts.push_back(script->Clone());
  }

  return clone;
}

void NativeScriptComponent::OnInitialize() {
  for (const Scope<NativeScript> &script : m_Scripts) {
    if (script)
      script->Create(GetEntity());
  }
}

void NativeScriptComponent::OnDestroy() {
  for (auto script = m_Scripts.rbegin(); script != m_Scripts.rend(); ++script) {
    if (*script)
      (*script)->Destroy();
  }
}

void NativeScriptComponent::Update(DeltaTime deltaTime) {
  for (const Scope<NativeScript> &script : m_Scripts) {
    if (script)
      script->Update(deltaTime);
  }
}

} // namespace Inferno
