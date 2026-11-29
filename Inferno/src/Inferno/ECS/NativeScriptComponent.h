#pragma once

#include "Inferno/ECS/Component.h"
#include "Inferno/ECS/NativeScript.h"

#include <type_traits>
#include <utility>
#include <vector>

namespace Inferno {

class NativeScriptComponent final : public Component {
public:
  NativeScript *AddScript(Scope<NativeScript> script);

  template <typename T, typename... Args> T *AddScript(Args &&...args) {
    static_assert(std::is_base_of_v<NativeScript, T>,
                  "AddScript: T must derive from NativeScript");

    if (T *existing = GetScript<T>())
      return existing;

    Scope<T> script = MakeScope<T>(std::forward<Args>(args)...);
    T *scriptPointer = script.get();
    m_Scripts.push_back(std::move(script));

    if (IsActive())
      scriptPointer->Create(GetEntity());

    return scriptPointer;
  }

  template <typename T> T *GetScript() const {
    static_assert(std::is_base_of_v<NativeScript, T>,
                  "GetScript: T must derive from NativeScript");

    for (const Scope<NativeScript> &script : m_Scripts) {
      if (T *typedScript = dynamic_cast<T *>(script.get()))
        return typedScript;
    }

    return nullptr;
  }

  template <typename T> bool RemoveScript() {
    static_assert(std::is_base_of_v<NativeScript, T>,
                  "RemoveScript: T must derive from NativeScript");

    for (auto script = m_Scripts.begin(); script != m_Scripts.end(); ++script) {
      if (dynamic_cast<T *>(script->get())) {
        (*script)->Destroy();
        m_Scripts.erase(script);
        return true;
      }
    }

    return false;
  }

  const std::vector<Scope<NativeScript>> &GetScripts() const {
    return m_Scripts;
  }

  Scope<Component> Clone() override;

protected:
  void OnInitialize() override;
  void OnDestroy() override;
  void Update(DeltaTime deltaTime) override;

private:
  std::vector<Scope<NativeScript>> m_Scripts;
};

} // namespace Inferno
