#include "ShipBuoyancyScript.h"

#include "Inferno/ECS/Component.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace GameContent {

namespace {

float EvaluateOscillation(float elapsedTime, float period, float phase) {
  const float safePeriod = std::max(period, 0.01f);
  return std::sin(elapsedTime * 2.0f * std::numbers::pi_v<float> / safePeriod +
                  phase);
}

} // namespace

ShipBuoyancyScript::ShipBuoyancyScript(float bobHeight, float bobPeriod,
                                       float pitchDegrees, float pitchPeriod,
                                       float rollDegrees, float rollPeriod)
    : m_BobHeight(bobHeight), m_BobPeriod(std::max(bobPeriod, 0.01f)),
      m_PitchRadians(glm::radians(pitchDegrees)),
      m_PitchPeriod(std::max(pitchPeriod, 0.01f)),
      m_RollRadians(glm::radians(rollDegrees)),
      m_RollPeriod(std::max(rollPeriod, 0.01f)) {}

Inferno::Scope<Inferno::NativeScript> ShipBuoyancyScript::Clone() const {
  return Inferno::MakeScope<ShipBuoyancyScript>(
      m_BobHeight, m_BobPeriod, glm::degrees(m_PitchRadians), m_PitchPeriod,
      glm::degrees(m_RollRadians), m_RollPeriod);
}

void ShipBuoyancyScript::OnCreate() {
  m_Transform = GetComponent<Inferno::TransformComponent>();
  m_ElapsedTime = 0.0f;
  m_LastPositionOffset = glm::vec3(0.0f);
  m_LastRotationOffset = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
}

void ShipBuoyancyScript::OnDestroy() {
  if (m_Transform) {
    m_Transform->SetPosition(m_Transform->GetPosition() -
                             m_LastPositionOffset);
    m_Transform->SetRotation(
        glm::normalize(m_Transform->GetRotation() *
                       glm::inverse(m_LastRotationOffset)));
  }

  m_Transform = nullptr;
}

void ShipBuoyancyScript::OnUpdate(Inferno::DeltaTime deltaTime) {
  if (!m_Transform)
    return;

  m_ElapsedTime += deltaTime.GetSeconds();

  const glm::vec3 basePosition =
      m_Transform->GetPosition() - m_LastPositionOffset;
  const glm::quat baseRotation =
      glm::normalize(m_Transform->GetRotation() *
                     glm::inverse(m_LastRotationOffset));

  const float bob = m_BobHeight *
                    EvaluateOscillation(m_ElapsedTime, m_BobPeriod, 0.0f);
  const float pitch =
      m_PitchRadians *
      EvaluateOscillation(m_ElapsedTime, m_PitchPeriod, 0.65f);
  const float roll =
      m_RollRadians *
      EvaluateOscillation(m_ElapsedTime, m_RollPeriod, 1.7f);

  m_LastPositionOffset = glm::vec3(0.0f, bob, 0.0f);
  const glm::quat pitchRotation =
      glm::angleAxis(pitch, glm::vec3(1.0f, 0.0f, 0.0f));
  const glm::quat rollRotation =
      glm::angleAxis(roll, glm::vec3(0.0f, 0.0f, 1.0f));
  m_LastRotationOffset = glm::normalize(pitchRotation * rollRotation);

  m_Transform->SetPosition(basePosition + m_LastPositionOffset);
  m_Transform->SetRotation(
      glm::normalize(baseRotation * m_LastRotationOffset));
}

} // namespace GameContent
