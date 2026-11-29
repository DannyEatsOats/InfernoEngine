#pragma once

#include "Inferno/Core/Memory.h"
#include "Inferno/ECS/Entity.h"
#include "Inferno/Utils/DeltaTime.h"

#include <type_traits>

namespace Inferno {

class NativeScriptComponent;
class Scene;

class NativeScript {
public:
  NativeScript() = default;
  NativeScript(const NativeScript &) noexcept {}
  NativeScript &operator=(const NativeScript &) noexcept {
    m_Entity = nullptr;
    m_Created = false;
    return *this;
  }
  virtual ~NativeScript() = default;

  virtual Scope<NativeScript> Clone() const = 0;

  Entity &GetEntity() const { return *m_Entity; }
  Scene &GetScene() const;

  template <typename T> T *GetComponent() const {
    static_assert(std::is_base_of_v<Component, T>,
                  "GetComponent: T must derive from Component");
    return m_Entity ? m_Entity->GetComponent<T>() : nullptr;
  }

protected:
  virtual void OnCreate() {}
  virtual void OnDestroy() {}
  virtual void OnUpdate(DeltaTime deltaTime) {}

private:
  void Create(Entity *entity);
  void Destroy();
  void Update(DeltaTime deltaTime);

private:
  Entity *m_Entity = nullptr;
  bool m_Created = false;

  friend class NativeScriptComponent;
};

} // namespace Inferno
