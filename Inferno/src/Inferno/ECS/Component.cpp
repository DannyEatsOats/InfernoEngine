#include <pch.h>

#include <cstddef>

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/trigonometric.hpp>

#include "Component.h"
#include "Entity.h"
#include "Inferno/Core/Log.h"
#include "Inferno/Core/Memory.h"
#include "Inferno/Renderer/Mesh.h"

namespace Inferno {
// -------- COMPONENT TYPE ID SYSTEM --------
size_t ComponentTypeIDSystem::s_NextTypeID = 0;

// -------- COMPONENT BASE --------
Component::~Component() = default;

void Component::Initialize() {
  if (m_State == State::Uninitialized) {
    m_State = State::Intializing;
    OnInitialize();
    m_State = State::Active;
  }
}

void Component::Destroy() {
  if (m_State == State::Active) {
    m_State = State::Destroying;
    OnDestroy();
    m_State = State::Destroyed;
  }
}

// -------- TRANSFORM COMPONENT --------
glm::mat4 TransformComponent::GetTransformmatrix() const {
  if (m_TransformDirty) {
    glm::mat4 translationMatrix = glm::translate(glm::mat4(1.0f), m_Position);
    glm::mat4 rotationMatrix = glm::mat4_cast(m_Rotation);
    glm::mat4 scaleMatrix = glm::scale(glm::mat4(1.0f), m_Scale);

    m_TransformMatrix = translationMatrix * rotationMatrix * scaleMatrix;
    m_TransformDirty = false;
  }
  return m_TransformMatrix;
}

Scope<Component> TransformComponent::Clone() {
  Scope<TransformComponent> cloned = MakeScope<TransformComponent>();

  cloned->m_Position = m_Position;
  cloned->m_Rotation = m_Rotation;
  cloned->m_Scale = m_Scale;
  cloned->m_TransformMatrix = m_TransformMatrix;
  cloned->m_TransformDirty = m_TransformDirty;

  return cloned;
}

// -------- CAMERA COMPONENT --------
void CameraComponent::SetPerspective(float fov, float aspect, float near,
                                     float far) {
  m_Camera.SetPerspective(fov, aspect, near, far);
}

void CameraComponent::SetOrthographic(float size, float aspect, float nearPlane,
                                      float farPlane) {
  m_Camera.SetOrthographic(size, aspect, nearPlane, farPlane);
}

void CameraComponent::SetAspectRatio(float aspect) {
  m_Camera.SetAspectRatio(aspect);
}

glm::mat4 CameraComponent::GetViewMatrix() const {
  auto transform = GetEntity()->GetComponent<TransformComponent>();
  if (!transform) {
    INFERNO_LOG_WARN("Entity {} with CameraComponent has no Transform!",
                     GetEntity()->GetName());
    return glm::mat4(1.0f);
  }

  glm::vec3 position = transform->GetPosition();
  glm::quat rotation = transform->GetRotation();

  // Local -Z
  glm::vec3 forward = rotation * glm::vec3(0.0f, 0.0f, -1.0f);
  // Local +Y
  glm::vec3 up = rotation * glm::vec3(0.0f, 1.0f, 0.0f);

  return glm::lookAt(position, position + forward, up);
}

glm::mat4 CameraComponent::GetProjectionMatrix() const {
  return m_Camera.GetProjectionMatrix();
}

Scope<Component> CameraComponent::Clone() {
  Scope<CameraComponent> cloned = MakeScope<CameraComponent>();

  cloned->m_Camera = m_Camera;

  return cloned;
}

// -------- COLOR COMPONENT --------
Scope<Component> ColorComponent::Clone() {
  return MakeScope<ColorComponent>(m_Color);
}

// -------- MATERIAL COMPONENT --------
MaterialComponent::MaterialComponent(const MaterialTemplate &materialTemplate)
    : MaterialComponent(MaterialInstance(materialTemplate)) {}

MaterialComponent::MaterialComponent(MaterialInstance materialInstance)
    : m_MaterialInstance(
          MakeScope<MaterialInstance>(std::move(materialInstance))) {
  SyncLegacyParametersFromInstance();
}

float MaterialComponent::GetMetallic() const {
  if (m_MaterialInstance) {
    const auto *metallic = m_MaterialInstance->GetParameter("Metallic");
    if (metallic && std::holds_alternative<float>(*metallic)) {
      return std::get<float>(*metallic);
    }
  }

  return m_Metallic;
}

float MaterialComponent::GetRoughness() const {
  if (m_MaterialInstance) {
    const auto *roughness = m_MaterialInstance->GetParameter("Roughness");
    if (roughness && std::holds_alternative<float>(*roughness)) {
      return std::get<float>(*roughness);
    }
  }

  return m_Roughness;
}

void MaterialComponent::SetMetallic(float metallic) {
  m_Metallic = glm::clamp(metallic, 0.0f, 1.0f);
  if (m_MaterialInstance) {
    m_MaterialInstance->SetParameter("Metallic", m_Metallic);
  }
}

void MaterialComponent::SetRoughness(float roughness) {
  m_Roughness = glm::clamp(roughness, 0.0f, 1.0f);
  if (m_MaterialInstance) {
    m_MaterialInstance->SetParameter("Roughness", m_Roughness);
  }
}

void MaterialComponent::SetMaterialInstance(MaterialInstance materialInstance) {
  m_MaterialInstance = MakeScope<MaterialInstance>(std::move(materialInstance));
  SyncLegacyParametersFromInstance();
}

void MaterialComponent::EnsureMaterialInstance(
    const MaterialTemplate &materialTemplate) {
  if (m_MaterialInstance) {
    return;
  }

  const float legacyMetallic = m_Metallic;
  const float legacyRoughness = m_Roughness;
  m_MaterialInstance = MakeScope<MaterialInstance>(materialTemplate);
  m_MaterialInstance->SetParameter("Metallic", legacyMetallic);
  m_MaterialInstance->SetParameter("Roughness", legacyRoughness);
}

void MaterialComponent::SyncLegacyParametersFromInstance() {
  if (!m_MaterialInstance) {
    return;
  }

  m_Metallic = GetMetallic();
  m_Roughness = GetRoughness();
}

Scope<Component> MaterialComponent::Clone() {
  if (m_MaterialInstance) {
    return MakeScope<MaterialComponent>(*m_MaterialInstance);
  }

  return MakeScope<MaterialComponent>(m_Metallic, m_Roughness);
}

// -------- DIRECTIONAL LIGHT COMPONENT --------
Scope<Component> DirectionalLightComponent::Clone() {
  Scope<DirectionalLightComponent> cloned =
      MakeScope<DirectionalLightComponent>();

  cloned->m_Color = m_Color;
  cloned->m_Intensity = m_Intensity;
  cloned->m_CastShadows = m_CastShadows;
  cloned->m_ShadowDistance = m_ShadowDistance;
  cloned->m_ShadowBias = m_ShadowBias;
  cloned->m_ShadowNormalBias = m_ShadowNormalBias;
  cloned->m_ShadowFilterRadius = m_ShadowFilterRadius;
  cloned->m_ShadowStrength = m_ShadowStrength;

  return cloned;
}

// -------- POINT LIGHT COMPONENT --------
Scope<Component> PointLightComponent::Clone() {
  Scope<PointLightComponent> cloned = MakeScope<PointLightComponent>();

  cloned->m_Color = m_Color;
  cloned->m_Intensity = m_Intensity;
  cloned->m_Range = m_Range;
  cloned->m_SourceRadius = m_SourceRadius;
  cloned->m_CastShadows = m_CastShadows;
  cloned->m_ShadowBias = m_ShadowBias;
  cloned->m_ShadowNormalBias = m_ShadowNormalBias;
  cloned->m_ShadowFilterRadius = m_ShadowFilterRadius;
  cloned->m_ShadowStrength = m_ShadowStrength;

  return cloned;
}

// -------- SPOT LIGHT COMPONENT --------
Scope<Component> SpotLightComponent::Clone() {
  Scope<SpotLightComponent> cloned = MakeScope<SpotLightComponent>();

  cloned->m_Color = m_Color;
  cloned->m_Intensity = m_Intensity;
  cloned->m_Range = m_Range;
  cloned->m_SourceRadius = m_SourceRadius;
  cloned->m_InnerConeAngleDegrees = m_InnerConeAngleDegrees;
  cloned->m_OuterConeAngleDegrees = m_OuterConeAngleDegrees;
  cloned->m_ConeFalloffExponent = m_ConeFalloffExponent;
  cloned->m_CastShadows = m_CastShadows;
  cloned->m_ShadowBias = m_ShadowBias;
  cloned->m_ShadowNormalBias = m_ShadowNormalBias;
  cloned->m_ShadowFilterRadius = m_ShadowFilterRadius;
  cloned->m_ShadowStrength = m_ShadowStrength;

  return cloned;
}

// -------- MESH COMPONENT --------
void MeshComponent::Render() {
  if (!m_Mesh || !/*m_Material*/ m_Texture) {
    INFERNO_LOG_WARN("Entity {} with MeshComponent has no Mesh or Material!",
                     GetEntity()->GetName());
    return;
  }

  auto transform = GetEntity()->GetComponent<TransformComponent>();
  if (!transform) {
    INFERNO_LOG_WARN("Entity {} with MeshComponent has no Transform!",
                     GetEntity()->GetName());
    return;
  }

  /*
  m_Material->Bind();
  m_Material->SetUniform("modelMatrix", transform->GetTransformmatrix());
  m_Mesh->Render();
  */
}

Scope<Component> MeshComponent::Clone() {
  Scope<MeshComponent> cloned = MakeScope<MeshComponent>(m_Mesh, m_Texture);
  return cloned;
}
} // namespace Inferno
