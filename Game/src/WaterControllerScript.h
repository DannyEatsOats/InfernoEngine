#pragma once

#include "Inferno/ECS/NativeScript.h"

#include <cstdint>

#include <glm/glm.hpp>

namespace Inferno {
class MaterialInstance;
}

namespace GameContent {

class WaterControllerScript final : public Inferno::NativeScript {
public:
  explicit WaterControllerScript(uint32_t randomSeed = 0x7A6D31E5u,
                                 float holdDuration = 4.0f,
                                 float transitionDuration = 4.0f);

  Inferno::Scope<Inferno::NativeScript> Clone() const override;

  uint32_t GetInitialRandomSeed() const { return m_InitialRandomSeed; }
  float GetHoldDuration() const { return m_HoldDuration; }
  float GetTransitionDuration() const { return m_TransitionDuration; }

protected:
  void OnCreate() override;
  void OnDestroy() override;
  void OnUpdate(Inferno::DeltaTime deltaTime) override;

private:
  void BeginWaveTransition();
  glm::vec4 GenerateReplacementWave(const glm::vec4 &sourceWave);
  float NextRandom01();

private:
  Inferno::MaterialInstance *m_Material = nullptr;
  uint32_t m_InitialRandomSeed = 0;
  uint32_t m_RandomState = 0;
  uint32_t m_WaveIndex = 0;

  float m_HoldDuration = 4.0f;
  float m_TransitionDuration = 4.0f;
  float m_HoldElapsed = 0.0f;
  float m_TransitionElapsed = 0.0f;

  bool m_IsTransitioning = false;
  glm::vec4 m_SourceWave{0.0f};
  glm::vec4 m_TargetWave{0.0f};
};

} // namespace GameContent
