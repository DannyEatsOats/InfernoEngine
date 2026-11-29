#include "WaterControllerScript.h"

#include "WaterMaterial.h"

#include "Inferno/ECS/Component.h"
#include "Inferno/Renderer/Material/MaterialInstance.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>

namespace GameContent {

namespace {

constexpr uint32_t WaveCount = 4;

size_t GetWaveParameterIndex(uint32_t waveIndex) {
  return static_cast<size_t>(OceanWaterParameter::Wave0) + waveIndex;
}

} // namespace

WaterControllerScript::WaterControllerScript(uint32_t randomSeed,
                                             float holdDuration,
                                             float transitionDuration)
    : m_InitialRandomSeed(randomSeed), m_RandomState(randomSeed),
      m_HoldDuration(std::max(holdDuration, 0.0f)),
      m_TransitionDuration(std::max(transitionDuration, 0.01f)) {}

Inferno::Scope<Inferno::NativeScript> WaterControllerScript::Clone() const {
  return Inferno::MakeScope<WaterControllerScript>(
      m_InitialRandomSeed, m_HoldDuration, m_TransitionDuration);
}

void WaterControllerScript::OnCreate() {
  m_RandomState = m_InitialRandomSeed;
  m_WaveIndex = 0;
  m_HoldElapsed = 0.0f;
  m_TransitionElapsed = 0.0f;
  m_IsTransitioning = false;

  Inferno::MaterialComponent *materialComponent =
      GetComponent<Inferno::MaterialComponent>();
  if (!materialComponent)
    return;

  Inferno::MaterialInstance *material =
      materialComponent->GetMaterialInstance();
  if (!material ||
      material->GetTemplate().GetName() != OceanWaterMaterialName) {
    return;
  }

  m_Material = material;
}

void WaterControllerScript::OnDestroy() { m_Material = nullptr; }

void WaterControllerScript::OnUpdate(Inferno::DeltaTime deltaTime) {
  if (!m_Material)
    return;

  const float elapsedSeconds = deltaTime.GetSeconds();
  if (!m_IsTransitioning) {
    m_HoldElapsed += elapsedSeconds;
    if (m_HoldElapsed < m_HoldDuration)
      return;

    BeginWaveTransition();
  }

  m_TransitionElapsed += elapsedSeconds;
  const float halfDuration = m_TransitionDuration * 0.5f;
  glm::vec4 displayedWave;

  if (m_TransitionElapsed < halfDuration) {
    const float fadeOut =
        1.0f - glm::clamp(m_TransitionElapsed / halfDuration, 0.0f, 1.0f);
    displayedWave = m_SourceWave;
    displayedWave.w = m_SourceWave.w * fadeOut;
  } else {
    const float fadeIn = glm::clamp(
        (m_TransitionElapsed - halfDuration) / halfDuration, 0.0f, 1.0f);
    displayedWave = m_TargetWave;
    displayedWave.w = m_TargetWave.w * fadeIn;
  }

  m_Material->SetParameter(GetWaveParameterIndex(m_WaveIndex), displayedWave);

  if (m_TransitionElapsed >= m_TransitionDuration) {
    m_Material->SetParameter(GetWaveParameterIndex(m_WaveIndex), m_TargetWave);
    m_WaveIndex = (m_WaveIndex + 1) % WaveCount;
    m_HoldElapsed = 0.0f;
    m_TransitionElapsed = 0.0f;
    m_IsTransitioning = false;
  }
}

void WaterControllerScript::BeginWaveTransition() {
  const Inferno::MaterialParameterValue *parameter =
      m_Material->GetParameter(GetWaveParameterIndex(m_WaveIndex));
  const glm::vec4 *wave =
      parameter ? std::get_if<glm::vec4>(parameter) : nullptr;
  if (!wave) {
    m_HoldElapsed = 0.0f;
    return;
  }

  m_SourceWave = *wave;
  m_TargetWave = GenerateReplacementWave(m_SourceWave);
  m_TransitionElapsed = 0.0f;
  m_IsTransitioning = true;
}

glm::vec4 WaterControllerScript::GenerateReplacementWave(
    const glm::vec4 &sourceWave) {
  glm::vec2 sourceDirection(sourceWave.x, sourceWave.y);
  if (glm::length(sourceDirection) < 0.0001f) {
    sourceDirection = glm::vec2(1.0f, 0.0f);
  } else {
    sourceDirection = glm::normalize(sourceDirection);
  }

  const float sourceAngle = std::atan2(sourceDirection.y, sourceDirection.x);
  const float directionVariation =
      (NextRandom01() - 0.5f) * (std::numbers::pi_v<float> * 0.75f);
  const float targetAngle = sourceAngle + directionVariation;
  const glm::vec2 targetDirection(std::cos(targetAngle),
                                  std::sin(targetAngle));

  const float sourceWavelength = std::max(std::abs(sourceWave.z), 0.1f);
  const float wavelengthScale = 0.65f + NextRandom01() * 0.9f;
  const float targetWavelength =
      glm::clamp(sourceWavelength * wavelengthScale, 0.6f, 5.0f);

  const float amplitudeToLength = glm::clamp(
      std::abs(sourceWave.w) / sourceWavelength, 0.01f, 0.06f);
  const float amplitudeVariation = 0.8f + NextRandom01() * 0.4f;
  const float targetAmplitude =
      targetWavelength * amplitudeToLength * amplitudeVariation;

  return glm::vec4(targetDirection, targetWavelength, targetAmplitude);
}

float WaterControllerScript::NextRandom01() {
  if (m_RandomState == 0)
    m_RandomState = 0xA341316Cu;

  m_RandomState ^= m_RandomState << 13;
  m_RandomState ^= m_RandomState >> 17;
  m_RandomState ^= m_RandomState << 5;
  return static_cast<float>(m_RandomState) /
         static_cast<float>(UINT32_MAX);
}

} // namespace GameContent
