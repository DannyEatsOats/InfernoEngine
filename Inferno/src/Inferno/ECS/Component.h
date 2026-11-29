#pragma once

#include "Inferno/Core/Memory.h"
#include "Inferno/Renderer/Camera.h"
#include "Inferno/Renderer/Material/MaterialInstance.h"
#include "Inferno/Renderer/Texture.h"
#include "Inferno/Utils/DeltaTime.h"
#include "glm/ext/matrix_float4x4.hpp"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Inferno {

class Entity;

class ComponentTypeIDSystem {
public:
  template <typename T> static size_t GetTypeID() {
    static size_t typeID = s_NextTypeID++;
    return typeID;
  }

private:
  static size_t s_NextTypeID;
};

class Component {
public:
  enum class State {
    Uninitialized = 0,
    Intializing,
    Active,
    Destroying,
    Destroyed
  };

public:
  virtual ~Component();

  virtual Scope<Component> Clone() = 0;

  void Initialize();
  void Destroy();

  bool IsActive() const { return m_State == State::Active; }

  Entity *GetEntity() const { return m_Entity; }
  void SetEntity(Entity *entity) { m_Entity = entity; }

  template <typename T> static size_t GetTypeID() {
    return ComponentTypeIDSystem::GetTypeID<T>();
  }

protected:
  virtual void OnInitialize() {}
  virtual void OnDestroy() {}
  virtual void Update(DeltaTime deltaTime) {}
  virtual void Render() {}

protected:
  State m_State = State::Uninitialized;
  Entity *m_Entity = nullptr;

  friend class Entity;
};

// -------- TRANSFORM COMPONENT --------
class TransformComponent : public Component {
public:
  const glm::vec3 &GetPosition() const { return m_Position; }
  const glm::quat &GetRotation() const { return m_Rotation; }
  const glm::vec3 &GetScale() const { return m_Scale; }

  void SetPosition(const glm::vec3 &pos) {
    m_Position = pos;
    m_TransformDirty = true;
  }

  void SetRotation(const glm::quat &rot) {
    m_Rotation = glm::normalize(rot);
    m_TransformDirty = true;
  }

  void SetScale(const glm::vec3 &scale) {
    m_Scale = scale;
    m_TransformDirty = true;
  }

  glm::mat4 GetTransformmatrix() const;

  Scope<Component> Clone() override;

private:
  glm::vec3 m_Position = glm::vec3(0.0f, 0.0f, 0.0f);
  glm::quat m_Rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
  glm::vec3 m_Scale = glm::vec3(1.0f);

  mutable glm::mat4 m_TransformMatrix = glm::mat4(1.0f);
  mutable bool m_TransformDirty = true;
};

// -------- CAMERA COMPONENT --------
class CameraComponent : public Component {
public:
  void SetPerspective(float fov, float aspect, float near, float far);
  void SetOrthographic(float size, float aspect, float nearPlane,
                       float farPlane);
  void SetAspectRatio(float aspect);
  glm::mat4 GetViewMatrix() const;
  glm::mat4 GetProjectionMatrix() const;

  const Camera &GetCamera() const { return m_Camera; }

  Scope<Component> Clone() override;

private:
  Camera m_Camera;
};

// -------- COLOR COMPONENT --------
class ColorComponent : public Component {
public:
  explicit ColorComponent(const glm::vec4 &color = glm::vec4(1.0f))
      : m_Color(color) {}

  const glm::vec4 &GetColor() const { return m_Color; }
  void SetColor(const glm::vec4 &color) { m_Color = color; }

  Scope<Component> Clone() override;

private:
  glm::vec4 m_Color{1.0f};
};

// -------- MATERIAL COMPONENT --------
class MaterialComponent : public Component {
public:
  explicit MaterialComponent(float metallic = 0.0f, float roughness = 0.7f) {
    SetMetallic(metallic);
    SetRoughness(roughness);
  }

  explicit MaterialComponent(const MaterialTemplate &materialTemplate);
  explicit MaterialComponent(MaterialInstance materialInstance);

  float GetMetallic() const;
  float GetRoughness() const;

  MaterialInstance *GetMaterialInstance() { return m_MaterialInstance.get(); }
  const MaterialInstance *GetMaterialInstance() const {
    return m_MaterialInstance.get();
  }

  void SetMetallic(float metallic);
  void SetRoughness(float roughness);
  void SetMaterialInstance(MaterialInstance materialInstance);
  void EnsureMaterialInstance(const MaterialTemplate &materialTemplate);

  Scope<Component> Clone() override;

private:
  void SyncLegacyParametersFromInstance();

  float m_Metallic = 0.0f;
  float m_Roughness = 0.7f;
  Scope<MaterialInstance> m_MaterialInstance;
};

// -------- DIRECTIONAL LIGHT COMPONENT --------
class DirectionalLightComponent : public Component {
public:
  const glm::vec3 &GetColor() const { return m_Color; }
  float GetIntensity() const { return m_Intensity; }
  bool GetCastShadows() const { return m_CastShadows; }
  float GetShadowDistance() const { return m_ShadowDistance; }
  float GetShadowBias() const { return m_ShadowBias; }
  float GetShadowNormalBias() const { return m_ShadowNormalBias; }
  int32_t GetShadowFilterRadius() const { return m_ShadowFilterRadius; }
  float GetShadowStrength() const { return m_ShadowStrength; }

  void SetColor(const glm::vec3 &color) { m_Color = color; }
  void SetIntensity(float intensity) { m_Intensity = intensity; }
  void SetCastShadows(bool castShadows) { m_CastShadows = castShadows; }
  void SetShadowDistance(float distance) {
    m_ShadowDistance = glm::max(distance, 1.0f);
  }
  void SetShadowBias(float bias) { m_ShadowBias = glm::max(bias, 0.0f); }
  void SetShadowNormalBias(float bias) {
    m_ShadowNormalBias = glm::max(bias, 0.0f);
  }
  void SetShadowFilterRadius(int32_t radius) {
    m_ShadowFilterRadius = glm::clamp(radius, 0, 3);
  }
  void SetShadowStrength(float strength) {
    m_ShadowStrength = glm::clamp(strength, 0.0f, 1.0f);
  }

  Scope<Component> Clone() override;

private:
  glm::vec3 m_Color{1.0f};
  float m_Intensity = 1.0f;
  bool m_CastShadows = true;
  float m_ShadowDistance = 35.0f;
  float m_ShadowBias = 0.0006f;
  float m_ShadowNormalBias = 0.0025f;
  int32_t m_ShadowFilterRadius = 1;
  float m_ShadowStrength = 1.0f;
};

// -------- POINT LIGHT COMPONENT --------
class PointLightComponent : public Component {
public:
  const glm::vec3 &GetColor() const { return m_Color; }
  float GetIntensity() const { return m_Intensity; }
  float GetRange() const { return m_Range; }
  float GetSourceRadius() const { return m_SourceRadius; }
  bool GetCastShadows() const { return m_CastShadows; }
  float GetShadowBias() const { return m_ShadowBias; }
  float GetShadowNormalBias() const { return m_ShadowNormalBias; }
  int32_t GetShadowFilterRadius() const { return m_ShadowFilterRadius; }
  float GetShadowStrength() const { return m_ShadowStrength; }

  void SetColor(const glm::vec3 &color) { m_Color = color; }
  void SetIntensity(float intensity) { m_Intensity = intensity; }
  void SetRange(float range) { m_Range = range; }
  void SetSourceRadius(float radius) {
    m_SourceRadius = glm::max(radius, 0.0f);
  }
  void SetCastShadows(bool castShadows) { m_CastShadows = castShadows; }
  void SetShadowBias(float bias) { m_ShadowBias = glm::max(bias, 0.0f); }
  void SetShadowNormalBias(float bias) {
    m_ShadowNormalBias = glm::max(bias, 0.0f);
  }
  void SetShadowFilterRadius(int32_t radius) {
    m_ShadowFilterRadius = glm::clamp(radius, 0, 3);
  }
  void SetShadowStrength(float strength) {
    m_ShadowStrength = glm::clamp(strength, 0.0f, 1.0f);
  }

  Scope<Component> Clone() override;

private:
  glm::vec3 m_Color{1.0f};
  float m_Intensity = 1.0f;
  float m_Range = 2.0f;
  float m_SourceRadius = 0.1f;
  bool m_CastShadows = false;
  float m_ShadowBias = 0.005f;
  float m_ShadowNormalBias = 0.02f;
  int32_t m_ShadowFilterRadius = 1;
  float m_ShadowStrength = 1.0f;
};

// -------- SPOT LIGHT COMPONENT --------
class SpotLightComponent : public Component {
public:
  const glm::vec3 &GetColor() const { return m_Color; }
  float GetIntensity() const { return m_Intensity; }
  float GetRange() const { return m_Range; }
  float GetSourceRadius() const { return m_SourceRadius; }
  float GetInnerConeAngleDegrees() const { return m_InnerConeAngleDegrees; }
  float GetOuterConeAngleDegrees() const { return m_OuterConeAngleDegrees; }
  float GetConeFalloffExponent() const { return m_ConeFalloffExponent; }
  bool GetCastShadows() const { return m_CastShadows; }
  float GetShadowBias() const { return m_ShadowBias; }
  float GetShadowNormalBias() const { return m_ShadowNormalBias; }
  int32_t GetShadowFilterRadius() const { return m_ShadowFilterRadius; }
  float GetShadowStrength() const { return m_ShadowStrength; }

  void SetColor(const glm::vec3 &color) { m_Color = color; }
  void SetIntensity(float intensity) { m_Intensity = intensity; }
  void SetRange(float range) { m_Range = range; }
  void SetSourceRadius(float radius) {
    m_SourceRadius = glm::max(radius, 0.0f);
  }
  void SetInnerConeAngleDegrees(float angle) {
    m_InnerConeAngleDegrees = angle;
  }
  void SetOuterConeAngleDegrees(float angle) {
    m_OuterConeAngleDegrees = angle;
  }
  void SetConeFalloffExponent(float exponent) {
    m_ConeFalloffExponent = exponent;
  }
  void SetCastShadows(bool castShadows) { m_CastShadows = castShadows; }
  void SetShadowBias(float bias) { m_ShadowBias = glm::max(bias, 0.0f); }
  void SetShadowNormalBias(float bias) {
    m_ShadowNormalBias = glm::max(bias, 0.0f);
  }
  void SetShadowFilterRadius(int32_t radius) {
    m_ShadowFilterRadius = glm::clamp(radius, 0, 3);
  }
  void SetShadowStrength(float strength) {
    m_ShadowStrength = glm::clamp(strength, 0.0f, 1.0f);
  }

  Scope<Component> Clone() override;

private:
  glm::vec3 m_Color{1.0f};
  float m_Intensity = 1.0f;
  float m_Range = 2.0f;
  float m_SourceRadius = 0.1f;
  float m_InnerConeAngleDegrees = 20.0f;
  float m_OuterConeAngleDegrees = 30.0f;
  float m_ConeFalloffExponent = 1.0f;
  bool m_CastShadows = false;
  float m_ShadowBias = 0.001f;
  float m_ShadowNormalBias = 0.005f;
  int32_t m_ShadowFilterRadius = 1;
  float m_ShadowStrength = 1.0f;
};

// -------- MESH COMPONENT --------
class Mesh;
class Material;
class MeshComponent : public Component {
public:
  explicit MeshComponent(Mesh *mesh, Texture *texture = nullptr)
      : m_Mesh(mesh), m_Texture(texture) {}

  void SetMesh(Mesh *mesh) { m_Mesh = mesh; }
  // void SetMaterial(Material *material) { m_Material = material; }
  void SetTexture(Texture *texture) { m_Texture = texture; }

  const Mesh *GetMesh() const { return m_Mesh; }
  // Material *GetMaterial() const { return m_Material; }
  Texture *GetTexture() { return m_Texture; }
  const Texture *GetTexture() const { return m_Texture; }

  virtual void Render() override;

  Scope<Component> Clone() override;

private:
  Mesh *m_Mesh = nullptr;
  // Material *m_Material = nullptr;
  Texture *m_Texture = nullptr;
};
} // namespace Inferno
