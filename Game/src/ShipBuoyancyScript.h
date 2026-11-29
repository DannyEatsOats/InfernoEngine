#pragma once

#include "Inferno/ECS/NativeScript.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Inferno {
class TransformComponent;
}

namespace GameContent {

class ShipBuoyancyScript final : public Inferno::NativeScript {
public:
  ShipBuoyancyScript(float bobHeight = 0.12f, float bobPeriod = 3.4f,
                     float pitchDegrees = 2.0f, float pitchPeriod = 4.6f,
                     float rollDegrees = 4.0f, float rollPeriod = 3.8f);

  Inferno::Scope<Inferno::NativeScript> Clone() const override;

  float GetBobHeight() const { return m_BobHeight; }
  float GetBobPeriod() const { return m_BobPeriod; }
  float GetPitchDegrees() const { return glm::degrees(m_PitchRadians); }
  float GetPitchPeriod() const { return m_PitchPeriod; }
  float GetRollDegrees() const { return glm::degrees(m_RollRadians); }
  float GetRollPeriod() const { return m_RollPeriod; }

protected:
  void OnCreate() override;
  void OnDestroy() override;
  void OnUpdate(Inferno::DeltaTime deltaTime) override;

private:
  Inferno::TransformComponent *m_Transform = nullptr;

  float m_BobHeight = 0.12f;
  float m_BobPeriod = 3.4f;
  float m_PitchRadians = 0.0f;
  float m_PitchPeriod = 4.6f;
  float m_RollRadians = 0.0f;
  float m_RollPeriod = 3.8f;
  float m_ElapsedTime = 0.0f;

  glm::vec3 m_LastPositionOffset{0.0f};
  glm::quat m_LastRotationOffset{1.0f, 0.0f, 0.0f, 0.0f};
};

} // namespace GameContent
