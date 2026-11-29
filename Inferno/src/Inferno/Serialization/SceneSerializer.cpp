#include "Inferno/Serialization/SceneSerializer.h"

#include "Inferno/ECS/Component.h"
#include "Inferno/ECS/Entity.h"
#include "Inferno/ECS/NativeScriptComponent.h"
#include "Inferno/ECS/NativeScriptRegistry.h"
#include "Inferno/ECS/Scene.h"
#include "Inferno/Renderer/Material/MaterialTemplate.h"
#include "Inferno/Renderer/Mesh.h"
#include "Inferno/Renderer/Texture.h"
#include "Inferno/Resource/ResourceManager.h"

#include <cmath>
#include <fstream>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace Inferno {
namespace {

using Json = nlohmann::json;

struct TransformRecord {
  glm::vec3 Position{0.0f};
  glm::quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
  glm::vec3 Scale{1.0f};
};

struct CameraRecord {
  CamType Type = CamType::PERSPECTIVE;
  float FieldOfView = 45.0f;
  float OrthographicSize = 1.0f;
  float Aspect = 16.0f / 9.0f;
  float NearPlane = 0.1f;
  float FarPlane = 100.0f;
};

struct ShadowRecord {
  bool CastShadows = false;
  float Bias = 0.0f;
  float NormalBias = 0.0f;
  int32_t FilterRadius = 1;
  float Strength = 1.0f;
};

struct DirectionalLightRecord {
  glm::vec3 Color{1.0f};
  float Intensity = 1.0f;
  float ShadowDistance = 35.0f;
  ShadowRecord Shadow;
};

struct PointLightRecord {
  glm::vec3 Color{1.0f};
  float Intensity = 1.0f;
  float Range = 2.0f;
  float SourceRadius = 0.1f;
  ShadowRecord Shadow;
};

struct SpotLightRecord {
  glm::vec3 Color{1.0f};
  float Intensity = 1.0f;
  float Range = 2.0f;
  float SourceRadius = 0.1f;
  float InnerConeAngle = 20.0f;
  float OuterConeAngle = 30.0f;
  float ConeFalloff = 1.0f;
  ShadowRecord Shadow;
};

struct MeshRecord {
  Mesh *MeshResource = nullptr;
  Texture *TextureResource = nullptr;
};

struct MaterialRecord {
  const MaterialTemplate *Template = nullptr;
  std::vector<std::pair<std::string, MaterialParameterValue>> Parameters;
};

struct EntityRecord {
  Entity::UUID UUID = Entity::NULL_UUID;
  std::string Name;
  bool Active = true;
  TransformRecord Transform;
  std::optional<CameraRecord> Camera;
  std::optional<glm::vec4> Color;
  std::optional<DirectionalLightRecord> DirectionalLight;
  std::optional<PointLightRecord> PointLight;
  std::optional<SpotLightRecord> SpotLight;
  std::optional<MeshRecord> Mesh;
  std::optional<MaterialRecord> Material;
  std::vector<Scope<NativeScript>> Scripts;
};

Json SerializeVector2(const glm::vec2 &value) {
  return {{"x", value.x}, {"y", value.y}};
}

Json SerializeVector3(const glm::vec3 &value) {
  return {{"x", value.x}, {"y", value.y}, {"z", value.z}};
}

Json SerializeQuaternion(const glm::quat &value) {
  return {{"x", value.x}, {"y", value.y}, {"z", value.z}, {"w", value.w}};
}

Json SerializeVector4(const glm::vec4 &value) {
  return {{"x", value.x}, {"y", value.y}, {"z", value.z}, {"w", value.w}};
}

Json SerializeShadow(const ShadowRecord &shadow) {
  return {
      {"cast", shadow.CastShadows},      {"bias", shadow.Bias},
      {"normalBias", shadow.NormalBias}, {"filterRadius", shadow.FilterRadius},
      {"strength", shadow.Strength},
  };
}

glm::vec3 DeserializeVector3(const Json &value) {
  return {value.at("x").get<float>(), value.at("y").get<float>(),
          value.at("z").get<float>()};
}

glm::vec2 DeserializeVector2(const Json &value) {
  return {value.at("x").get<float>(), value.at("y").get<float>()};
}

glm::quat DeserializeQuaternion(const Json &value) {
  return {value.at("w").get<float>(), value.at("x").get<float>(),
          value.at("y").get<float>(), value.at("z").get<float>()};
}

glm::vec4 DeserializeVector4(const Json &value) {
  return {value.at("x").get<float>(), value.at("y").get<float>(),
          value.at("z").get<float>(), value.at("w").get<float>()};
}

ShadowRecord DeserializeShadow(const Json &value) {
  return {
      .CastShadows = value.at("cast").get<bool>(),
      .Bias = value.at("bias").get<float>(),
      .NormalBias = value.at("normalBias").get<float>(),
      .FilterRadius = value.at("filterRadius").get<int32_t>(),
      .Strength = value.at("strength").get<float>(),
  };
}

bool IsFinite(const glm::vec3 &value) {
  return std::isfinite(value.x) && std::isfinite(value.y) &&
         std::isfinite(value.z);
}

bool IsFinite(const glm::vec2 &value) {
  return std::isfinite(value.x) && std::isfinite(value.y);
}

bool IsFinite(const glm::quat &value) {
  return std::isfinite(value.x) && std::isfinite(value.y) &&
         std::isfinite(value.z) && std::isfinite(value.w);
}

bool IsFinite(const glm::vec4 &value) {
  return std::isfinite(value.x) && std::isfinite(value.y) &&
         std::isfinite(value.z) && std::isfinite(value.w);
}

bool IsValidShadow(const ShadowRecord &shadow) {
  return std::isfinite(shadow.Bias) && shadow.Bias >= 0.0f &&
         std::isfinite(shadow.NormalBias) && shadow.NormalBias >= 0.0f &&
         shadow.FilterRadius >= 0 && shadow.FilterRadius <= 3 &&
         std::isfinite(shadow.Strength) && shadow.Strength >= 0.0f &&
         shadow.Strength <= 1.0f;
}

Json SerializeMaterialParameter(MaterialParameterType type,
                                const MaterialParameterValue &value) {
  if (std::holds_alternative<std::monostate>(value))
    return nullptr;

  switch (type) {
  case MaterialParameterType::Float:
    return std::get<float>(value);
  case MaterialParameterType::Float2:
    return SerializeVector2(std::get<glm::vec2>(value));
  case MaterialParameterType::Float3:
    return SerializeVector3(std::get<glm::vec3>(value));
  case MaterialParameterType::Float4:
  case MaterialParameterType::Color:
    return SerializeVector4(std::get<glm::vec4>(value));
  case MaterialParameterType::Int:
    return std::get<int32_t>(value);
  case MaterialParameterType::UInt:
    return std::get<uint32_t>(value);
  case MaterialParameterType::Bool:
    return std::get<bool>(value);
  case MaterialParameterType::Texture2D:
    return std::get<std::string>(value);
  }

  throw std::invalid_argument("Unknown material parameter type");
}

MaterialParameterValue DeserializeMaterialParameter(
    MaterialParameterType type, const Json &value) {
  if (value.is_null())
    return std::monostate{};

  switch (type) {
  case MaterialParameterType::Float: {
    const float result = value.get<float>();
    if (!std::isfinite(result))
      throw std::invalid_argument("Material float is not finite");
    return result;
  }
  case MaterialParameterType::Float2: {
    const glm::vec2 result = DeserializeVector2(value);
    if (!IsFinite(result))
      throw std::invalid_argument("Material float2 is not finite");
    return result;
  }
  case MaterialParameterType::Float3: {
    const glm::vec3 result = DeserializeVector3(value);
    if (!IsFinite(result))
      throw std::invalid_argument("Material float3 is not finite");
    return result;
  }
  case MaterialParameterType::Float4:
  case MaterialParameterType::Color: {
    const glm::vec4 result = DeserializeVector4(value);
    if (!IsFinite(result))
      throw std::invalid_argument("Material float4 is not finite");
    return result;
  }
  case MaterialParameterType::Int:
    return value.get<int32_t>();
  case MaterialParameterType::UInt:
    return value.get<uint32_t>();
  case MaterialParameterType::Bool:
    return value.get<bool>();
  case MaterialParameterType::Texture2D:
    return value.get<std::string>();
  }

  throw std::invalid_argument("Unknown material parameter type");
}

Json SerializeScriptStateValue(const NativeScriptStateValue &value) {
  return std::visit(
      [](const auto &typedValue) -> Json {
        using T = std::decay_t<decltype(typedValue)>;
        if constexpr (std::is_same_v<T, float>)
          return {{"type", "Float"}, {"value", typedValue}};
        else if constexpr (std::is_same_v<T, glm::vec2>)
          return {{"type", "Float2"},
                  {"value", SerializeVector2(typedValue)}};
        else if constexpr (std::is_same_v<T, glm::vec3>)
          return {{"type", "Float3"},
                  {"value", SerializeVector3(typedValue)}};
        else if constexpr (std::is_same_v<T, glm::vec4>)
          return {{"type", "Float4"},
                  {"value", SerializeVector4(typedValue)}};
        else if constexpr (std::is_same_v<T, int32_t>)
          return {{"type", "Int"}, {"value", typedValue}};
        else if constexpr (std::is_same_v<T, uint32_t>)
          return {{"type", "UInt"}, {"value", typedValue}};
        else if constexpr (std::is_same_v<T, bool>)
          return {{"type", "Bool"}, {"value", typedValue}};
        else
          return {{"type", "String"}, {"value", typedValue}};
      },
      value);
}

NativeScriptStateValue DeserializeScriptStateValue(const Json &value) {
  const std::string type = value.at("type").get<std::string>();
  const Json &storedValue = value.at("value");
  if (type == "Float") {
    const float result = storedValue.get<float>();
    if (!std::isfinite(result))
      throw std::invalid_argument("Script float is not finite");
    return result;
  }
  if (type == "Float2") {
    const glm::vec2 result = DeserializeVector2(storedValue);
    if (!IsFinite(result))
      throw std::invalid_argument("Script float2 is not finite");
    return result;
  }
  if (type == "Float3") {
    const glm::vec3 result = DeserializeVector3(storedValue);
    if (!IsFinite(result))
      throw std::invalid_argument("Script float3 is not finite");
    return result;
  }
  if (type == "Float4") {
    const glm::vec4 result = DeserializeVector4(storedValue);
    if (!IsFinite(result))
      throw std::invalid_argument("Script float4 is not finite");
    return result;
  }
  if (type == "Int")
    return storedValue.get<int32_t>();
  if (type == "UInt")
    return storedValue.get<uint32_t>();
  if (type == "Bool")
    return storedValue.get<bool>();
  if (type == "String")
    return storedValue.get<std::string>();
  throw std::invalid_argument("Unknown native script state value type");
}

SceneSerializationResult Failure(std::string error) {
  return {.Success = false, .Error = std::move(error)};
}

} // namespace

SceneSerializationResult
SceneSerializer::Save(const Scene &scene,
                      const NativeScriptRegistry &scripts,
                      const std::filesystem::path &path) {
  if (path.empty())
    return Failure("Scene path must not be empty");

  try {
    Json document{
        {"format", "InfernoScene"},
        {"version", FormatVersion},
        {"name", scene.m_Name},
        {"activeCamera", scene.m_ActiveCamera ? scene.m_ActiveCamera->GetUUID()
                                              : Entity::NULL_UUID},
        {"entities", Json::array()},
    };

    for (const Entity *entity : scene.m_Entities) {
      if (!entity)
        continue;

      const TransformComponent *transform =
          entity->GetComponent<TransformComponent>();
      if (!transform) {
        return Failure("Entity '" + entity->GetName() +
                       "' has no TransformComponent");
      }

      Json components;
      components["Transform"] = {
          {"position", SerializeVector3(transform->GetPosition())},
          {"rotation", SerializeQuaternion(transform->GetRotation())},
          {"scale", SerializeVector3(transform->GetScale())},
      };

      const CameraComponent *cameraComponent =
          entity->GetComponent<CameraComponent>();
      if (cameraComponent) {
        const Camera &camera = cameraComponent->GetCamera();
        Json cameraJson{
            {"projection", camera.GetType() == CamType::PERSPECTIVE
                               ? "Perspective"
                               : "Orthographic"},
            {"aspect", camera.GetAspect()},
            {"near", camera.GetNear()},
            {"far", camera.GetFar()},
        };
        if (camera.GetType() == CamType::PERSPECTIVE)
          cameraJson["fieldOfView"] = camera.GetFOV();
        else
          cameraJson["size"] = camera.GetOrthographicSize();
        components["Camera"] = std::move(cameraJson);
      }

      if (const ColorComponent *color =
              entity->GetComponent<ColorComponent>()) {
        components["Color"] = {
            {"value", SerializeVector4(color->GetColor())},
        };
      }

      if (const DirectionalLightComponent *light =
              entity->GetComponent<DirectionalLightComponent>()) {
        const ShadowRecord shadow{
            .CastShadows = light->GetCastShadows(),
            .Bias = light->GetShadowBias(),
            .NormalBias = light->GetShadowNormalBias(),
            .FilterRadius = light->GetShadowFilterRadius(),
            .Strength = light->GetShadowStrength(),
        };
        components["DirectionalLight"] = {
            {"color", SerializeVector3(light->GetColor())},
            {"intensity", light->GetIntensity()},
            {"shadowDistance", light->GetShadowDistance()},
            {"shadow", SerializeShadow(shadow)},
        };
      }

      if (const PointLightComponent *light =
              entity->GetComponent<PointLightComponent>()) {
        const ShadowRecord shadow{
            .CastShadows = light->GetCastShadows(),
            .Bias = light->GetShadowBias(),
            .NormalBias = light->GetShadowNormalBias(),
            .FilterRadius = light->GetShadowFilterRadius(),
            .Strength = light->GetShadowStrength(),
        };
        components["PointLight"] = {
            {"color", SerializeVector3(light->GetColor())},
            {"intensity", light->GetIntensity()},
            {"range", light->GetRange()},
            {"sourceRadius", light->GetSourceRadius()},
            {"shadow", SerializeShadow(shadow)},
        };
      }

      if (const SpotLightComponent *light =
              entity->GetComponent<SpotLightComponent>()) {
        const ShadowRecord shadow{
            .CastShadows = light->GetCastShadows(),
            .Bias = light->GetShadowBias(),
            .NormalBias = light->GetShadowNormalBias(),
            .FilterRadius = light->GetShadowFilterRadius(),
            .Strength = light->GetShadowStrength(),
        };
        components["SpotLight"] = {
            {"color", SerializeVector3(light->GetColor())},
            {"intensity", light->GetIntensity()},
            {"range", light->GetRange()},
            {"sourceRadius", light->GetSourceRadius()},
            {"innerConeAngle", light->GetInnerConeAngleDegrees()},
            {"outerConeAngle", light->GetOuterConeAngleDegrees()},
            {"coneFalloff", light->GetConeFalloffExponent()},
            {"shadow", SerializeShadow(shadow)},
        };
      }

      if (const MeshComponent *meshComponent =
              entity->GetComponent<MeshComponent>()) {
        const Mesh *mesh = meshComponent->GetMesh();
        if (!mesh) {
          return Failure("Entity '" + entity->GetName() +
                         "' has a MeshComponent without a mesh resource");
        }

        Json meshJson{{"mesh", mesh->GetID()}};
        if (const Texture *texture = meshComponent->GetTexture())
          meshJson["texture"] = texture->GetID();
        else
          meshJson["texture"] = nullptr;
        components["Mesh"] = std::move(meshJson);
      }

      if (const MaterialComponent *materialComponent =
              entity->GetComponent<MaterialComponent>()) {
        const MaterialInstance *material =
            materialComponent->GetMaterialInstance();
        if (!material) {
          return Failure("Entity '" + entity->GetName() +
                         "' has an unresolved MaterialComponent");
        }

        const MaterialTemplate &materialTemplate = material->GetTemplate();
        const auto &definitions =
            materialTemplate.GetDescription().Parameters;
        const std::span<const MaterialParameterValue> values =
            material->GetParameters();
        if (definitions.size() != values.size()) {
          return Failure("Entity '" + entity->GetName() +
                         "' has inconsistent material parameter data");
        }

        Json parameters = Json::object();
        for (size_t parameterIndex = 0;
             parameterIndex < definitions.size(); ++parameterIndex) {
          if (!IsMaterialParameterValueCompatible(
                  definitions[parameterIndex].Type, values[parameterIndex])) {
            return Failure("Entity '" + entity->GetName() +
                           "' has an invalid material parameter '" +
                           definitions[parameterIndex].Name + "'");
          }
          parameters[definitions[parameterIndex].Name] =
              SerializeMaterialParameter(definitions[parameterIndex].Type,
                                         values[parameterIndex]);
        }

        components["Material"] = {
            {"template", std::string(materialTemplate.GetName())},
            {"parameters", std::move(parameters)},
        };
      }

      if (const NativeScriptComponent *scriptComponent =
              entity->GetComponent<NativeScriptComponent>()) {
        Json serializedScripts = Json::array();
        for (const Scope<NativeScript> &script :
             scriptComponent->GetScripts()) {
          if (!script)
            continue;

          std::string typeName;
          NativeScriptState state;
          if (!scripts.Serialize(*script, typeName, state)) {
            return Failure("Entity '" + entity->GetName() +
                           "' contains an unregistered native script");
          }

          Json serializedState = Json::object();
          for (const auto &[name, value] : state.GetValues())
            serializedState[name] = SerializeScriptStateValue(value);

          serializedScripts.push_back({
              {"type", std::move(typeName)},
              {"state", std::move(serializedState)},
          });
        }
        components["NativeScripts"] = std::move(serializedScripts);
      }

      document["entities"].push_back({
          {"id", entity->GetUUID()},
          {"name", entity->GetName()},
          {"active", entity->IsActive()},
          {"components", std::move(components)},
      });
    }

    if (!path.parent_path().empty())
      std::filesystem::create_directories(path.parent_path());

    std::filesystem::path temporaryPath = path;
    temporaryPath += ".tmp";
    {
      std::ofstream output(temporaryPath, std::ios::binary | std::ios::trunc);
      if (!output)
        return Failure("Could not open temporary scene file for writing: " +
                       temporaryPath.string());
      output << document.dump(2) << '\n';
      output.close();
      if (!output)
        return Failure("Failed while writing scene file: " +
                       temporaryPath.string());
    }

    std::filesystem::rename(temporaryPath, path);
    return {.Success = true};
  } catch (const std::exception &exception) {
    std::error_code ignored;
    std::filesystem::path temporaryPath = path;
    temporaryPath += ".tmp";
    std::filesystem::remove(temporaryPath, ignored);
    return Failure(exception.what());
  }
}

SceneSerializationResult
SceneSerializer::Load(Scene &destination, ResourceManager &resources,
                      const NativeScriptRegistry &scripts,
                      const std::filesystem::path &path) {
  if (path.empty())
    return Failure("Scene path must not be empty");

  try {
    std::ifstream input(path, std::ios::binary);
    if (!input)
      return Failure("Could not open scene file: " + path.string());

    Json document;
    input >> document;

    if (!document.is_object() ||
        document.value("format", std::string{}) != "InfernoScene") {
      return Failure("File is not an Inferno scene");
    }
    if (document.value("version", 0u) != FormatVersion) {
      return Failure("Unsupported Inferno scene version");
    }
    if (!document.contains("entities") || !document["entities"].is_array()) {
      return Failure("Scene does not contain an entity array");
    }

    const std::string sceneName = document.at("name").get<std::string>();
    const Entity::UUID activeCameraUUID =
        document.value("activeCamera", Entity::NULL_UUID);
    std::vector<EntityRecord> records;
    records.reserve(document["entities"].size());
    std::unordered_set<Entity::UUID> entityUUIDs;
    std::unordered_set<Entity::UUID> cameraEntityUUIDs;

    for (const Json &entityJson : document["entities"]) {
      EntityRecord record;
      record.UUID = entityJson.at("id").get<Entity::UUID>();
      record.Name = entityJson.at("name").get<std::string>();
      record.Active = entityJson.value("active", true);
      if (record.UUID == Entity::NULL_UUID ||
          !entityUUIDs.insert(record.UUID).second) {
        return Failure("Scene contains a null or duplicate entity UUID");
      }

      const Json &components = entityJson.at("components");
      const Json &transform = components.at("Transform");
      record.Transform.Position = DeserializeVector3(transform.at("position"));
      record.Transform.Rotation =
          DeserializeQuaternion(transform.at("rotation"));
      record.Transform.Scale = DeserializeVector3(transform.at("scale"));
      if (!IsFinite(record.Transform.Position) ||
          !IsFinite(record.Transform.Rotation) ||
          !IsFinite(record.Transform.Scale) ||
          glm::length(record.Transform.Rotation) < 0.000001f) {
        return Failure("Entity '" + record.Name +
                       "' contains an invalid transform");
      }

      if (components.contains("Camera")) {
        const Json &cameraJson = components.at("Camera");
        CameraRecord camera;
        const std::string projection =
            cameraJson.at("projection").get<std::string>();
        if (projection == "Perspective")
          camera.Type = CamType::PERSPECTIVE;
        else if (projection == "Orthographic")
          camera.Type = CamType::ORTHOGRAPHIC;
        else
          return Failure("Entity '" + record.Name +
                         "' has an unknown camera projection");

        camera.Aspect = cameraJson.at("aspect").get<float>();
        camera.NearPlane = cameraJson.at("near").get<float>();
        camera.FarPlane = cameraJson.at("far").get<float>();
        if (camera.Type == CamType::PERSPECTIVE)
          camera.FieldOfView = cameraJson.at("fieldOfView").get<float>();
        else
          camera.OrthographicSize = cameraJson.at("size").get<float>();

        const bool validProjection =
            std::isfinite(camera.Aspect) && camera.Aspect > 0.0f &&
            std::isfinite(camera.NearPlane) && camera.NearPlane > 0.0f &&
            std::isfinite(camera.FarPlane) &&
            camera.FarPlane > camera.NearPlane &&
            (camera.Type != CamType::PERSPECTIVE ||
             (std::isfinite(camera.FieldOfView) && camera.FieldOfView > 0.0f &&
              camera.FieldOfView < 180.0f)) &&
            (camera.Type != CamType::ORTHOGRAPHIC ||
             (std::isfinite(camera.OrthographicSize) &&
              camera.OrthographicSize > 0.0f));
        if (!validProjection)
          return Failure("Entity '" + record.Name +
                         "' contains invalid camera settings");
        record.Camera = camera;
        cameraEntityUUIDs.insert(record.UUID);
      }

      if (components.contains("Color")) {
        record.Color = DeserializeVector4(components.at("Color").at("value"));
        if (!IsFinite(*record.Color)) {
          return Failure("Entity '" + record.Name +
                         "' contains an invalid color");
        }
      }

      if (components.contains("DirectionalLight")) {
        const Json &lightJson = components.at("DirectionalLight");
        DirectionalLightRecord light;
        light.Color = DeserializeVector3(lightJson.at("color"));
        light.Intensity = lightJson.at("intensity").get<float>();
        light.ShadowDistance = lightJson.at("shadowDistance").get<float>();
        light.Shadow = DeserializeShadow(lightJson.at("shadow"));
        if (!IsFinite(light.Color) || !std::isfinite(light.Intensity) ||
            light.Intensity < 0.0f || !std::isfinite(light.ShadowDistance) ||
            light.ShadowDistance < 1.0f || !IsValidShadow(light.Shadow)) {
          return Failure("Entity '" + record.Name +
                         "' contains invalid directional-light settings");
        }
        record.DirectionalLight = light;
      }

      if (components.contains("PointLight")) {
        const Json &lightJson = components.at("PointLight");
        PointLightRecord light;
        light.Color = DeserializeVector3(lightJson.at("color"));
        light.Intensity = lightJson.at("intensity").get<float>();
        light.Range = lightJson.at("range").get<float>();
        light.SourceRadius = lightJson.at("sourceRadius").get<float>();
        light.Shadow = DeserializeShadow(lightJson.at("shadow"));
        if (!IsFinite(light.Color) || !std::isfinite(light.Intensity) ||
            light.Intensity < 0.0f || !std::isfinite(light.Range) ||
            light.Range < 0.0f || !std::isfinite(light.SourceRadius) ||
            light.SourceRadius < 0.0f || !IsValidShadow(light.Shadow)) {
          return Failure("Entity '" + record.Name +
                         "' contains invalid point-light settings");
        }
        record.PointLight = light;
      }

      if (components.contains("SpotLight")) {
        const Json &lightJson = components.at("SpotLight");
        SpotLightRecord light;
        light.Color = DeserializeVector3(lightJson.at("color"));
        light.Intensity = lightJson.at("intensity").get<float>();
        light.Range = lightJson.at("range").get<float>();
        light.SourceRadius = lightJson.at("sourceRadius").get<float>();
        light.InnerConeAngle = lightJson.at("innerConeAngle").get<float>();
        light.OuterConeAngle = lightJson.at("outerConeAngle").get<float>();
        light.ConeFalloff = lightJson.at("coneFalloff").get<float>();
        light.Shadow = DeserializeShadow(lightJson.at("shadow"));
        if (!IsFinite(light.Color) || !std::isfinite(light.Intensity) ||
            light.Intensity < 0.0f || !std::isfinite(light.Range) ||
            light.Range < 0.0f || !std::isfinite(light.SourceRadius) ||
            light.SourceRadius < 0.0f || !std::isfinite(light.InnerConeAngle) ||
            light.InnerConeAngle < 0.0f ||
            !std::isfinite(light.OuterConeAngle) ||
            light.OuterConeAngle < light.InnerConeAngle ||
            light.OuterConeAngle >= 90.0f ||
            !std::isfinite(light.ConeFalloff) || light.ConeFalloff <= 0.0f ||
            !IsValidShadow(light.Shadow)) {
          return Failure("Entity '" + record.Name +
                         "' contains invalid spot-light settings");
        }
        record.SpotLight = light;
      }

      if (components.contains("Mesh")) {
        const Json &meshJson = components.at("Mesh");
        const std::string meshID = meshJson.at("mesh").get<std::string>();
        if (meshID.empty()) {
          return Failure("Entity '" + record.Name +
                         "' contains an empty mesh resource ID");
        }

        MeshRecord meshRecord;
        meshRecord.MeshResource = resources.LoadMesh(meshID);
        if (!meshRecord.MeshResource) {
          return Failure("Entity '" + record.Name +
                         "' could not load mesh resource '" + meshID + "'");
        }

        if (meshJson.contains("texture") && !meshJson.at("texture").is_null()) {
          const std::string textureID =
              meshJson.at("texture").get<std::string>();
          if (textureID.empty()) {
            return Failure("Entity '" + record.Name +
                           "' contains an empty texture resource ID");
          }
          meshRecord.TextureResource = resources.LoadTexture(textureID);
          if (!meshRecord.TextureResource) {
            return Failure("Entity '" + record.Name +
                           "' could not load texture resource '" + textureID +
                           "'");
          }
        }
        record.Mesh = meshRecord;
      }

      if (components.contains("Material")) {
        const Json &materialJson = components.at("Material");
        const std::string templateName =
            materialJson.at("template").get<std::string>();
        const MaterialTemplate *materialTemplate =
            resources.GetMaterialTemplateRegistry().Find(templateName);
        if (!materialTemplate) {
          return Failure("Entity '" + record.Name +
                         "' references unregistered material template '" +
                         templateName + "'");
        }

        const Json &parameters = materialJson.at("parameters");
        if (!parameters.is_object()) {
          return Failure("Entity '" + record.Name +
                         "' has a non-object material parameter block");
        }

        MaterialRecord materialRecord{.Template = materialTemplate};
        MaterialInstance validatedInstance(*materialTemplate);
        const auto &definitions = materialTemplate->GetDescription().Parameters;
        for (auto parameterIt = parameters.begin();
             parameterIt != parameters.end(); ++parameterIt) {
          const std::optional<size_t> parameterIndex =
              materialTemplate->FindParameterIndex(parameterIt.key());
          if (!parameterIndex) {
            return Failure("Entity '" + record.Name +
                           "' contains unknown material parameter '" +
                           parameterIt.key() + "'");
          }

          const MaterialParameterDefinition &definition =
              definitions[*parameterIndex];
          MaterialParameterValue parameterValue =
              DeserializeMaterialParameter(definition.Type,
                                           parameterIt.value());
          if (!validatedInstance.SetParameter(*parameterIndex,
                                              parameterValue)) {
            return Failure("Entity '" + record.Name +
                           "' contains an invalid value for material parameter '" +
                           definition.Name + "'");
          }
          materialRecord.Parameters.emplace_back(definition.Name,
                                                 std::move(parameterValue));
        }
        record.Material = std::move(materialRecord);
      }

      if (components.contains("NativeScripts")) {
        const Json &scriptArray = components.at("NativeScripts");
        if (!scriptArray.is_array()) {
          return Failure("Entity '" + record.Name +
                         "' has a non-array native script block");
        }

        std::unordered_set<std::string> scriptTypes;
        record.Scripts.reserve(scriptArray.size());
        for (const Json &scriptJson : scriptArray) {
          const std::string typeName = scriptJson.at("type").get<std::string>();
          if (typeName.empty() || !scriptTypes.insert(typeName).second) {
            return Failure("Entity '" + record.Name +
                           "' contains an empty or duplicate native script type");
          }

          const Json &serializedState = scriptJson.at("state");
          if (!serializedState.is_object()) {
            return Failure("Entity '" + record.Name + "' script '" +
                           typeName + "' has a non-object state block");
          }

          NativeScriptState state;
          for (auto stateIt = serializedState.begin();
               stateIt != serializedState.end(); ++stateIt) {
            if (!state.SetValue(stateIt.key(),
                                DeserializeScriptStateValue(stateIt.value()))) {
              return Failure("Entity '" + record.Name + "' script '" +
                             typeName + "' contains a duplicate state field");
            }
          }

          Scope<NativeScript> script = scripts.Create(typeName, state);
          if (!script) {
            return Failure("Entity '" + record.Name +
                           "' references unregistered native script '" +
                           typeName + "'");
          }
          record.Scripts.push_back(std::move(script));
        }
      }

      records.push_back(std::move(record));
    }

    if (activeCameraUUID != Entity::NULL_UUID &&
        !entityUUIDs.contains(activeCameraUUID)) {
      return Failure("Active camera references an unknown entity UUID");
    }
    if (activeCameraUUID != Entity::NULL_UUID &&
        !cameraEntityUUIDs.contains(activeCameraUUID)) {
      return Failure("Active camera entity has no CameraComponent");
    }
    if (!destination.m_Entities.empty()) {
      return Failure("Scene deserialization destination must be empty");
    }

    destination.m_ResourceManager = &resources;
    destination.m_Name = sceneName;
    for (EntityRecord &record : records) {
      Entity *entity = destination.CreateEntity(record.Name, record.UUID);
      entity->SetActive(record.Active);

      TransformComponent *transform =
          entity->GetComponent<TransformComponent>();
      transform->SetPosition(record.Transform.Position);
      transform->SetRotation(record.Transform.Rotation);
      transform->SetScale(record.Transform.Scale);

      if (record.Camera) {
        CameraComponent *camera = entity->AddComponent<CameraComponent>();
        if (record.Camera->Type == CamType::PERSPECTIVE) {
          camera->SetPerspective(
              record.Camera->FieldOfView, record.Camera->Aspect,
              record.Camera->NearPlane, record.Camera->FarPlane);
        } else {
          camera->SetOrthographic(
              record.Camera->OrthographicSize, record.Camera->Aspect,
              record.Camera->NearPlane, record.Camera->FarPlane);
        }
      }

      if (record.Color)
        entity->AddComponent<ColorComponent>(*record.Color);

      if (record.DirectionalLight) {
        DirectionalLightComponent *light =
            entity->AddComponent<DirectionalLightComponent>();
        light->SetColor(record.DirectionalLight->Color);
        light->SetIntensity(record.DirectionalLight->Intensity);
        light->SetCastShadows(record.DirectionalLight->Shadow.CastShadows);
        light->SetShadowDistance(record.DirectionalLight->ShadowDistance);
        light->SetShadowBias(record.DirectionalLight->Shadow.Bias);
        light->SetShadowNormalBias(record.DirectionalLight->Shadow.NormalBias);
        light->SetShadowFilterRadius(
            record.DirectionalLight->Shadow.FilterRadius);
        light->SetShadowStrength(record.DirectionalLight->Shadow.Strength);
      }

      if (record.PointLight) {
        PointLightComponent *light =
            entity->AddComponent<PointLightComponent>();
        light->SetColor(record.PointLight->Color);
        light->SetIntensity(record.PointLight->Intensity);
        light->SetRange(record.PointLight->Range);
        light->SetSourceRadius(record.PointLight->SourceRadius);
        light->SetCastShadows(record.PointLight->Shadow.CastShadows);
        light->SetShadowBias(record.PointLight->Shadow.Bias);
        light->SetShadowNormalBias(record.PointLight->Shadow.NormalBias);
        light->SetShadowFilterRadius(record.PointLight->Shadow.FilterRadius);
        light->SetShadowStrength(record.PointLight->Shadow.Strength);
      }

      if (record.SpotLight) {
        SpotLightComponent *light = entity->AddComponent<SpotLightComponent>();
        light->SetColor(record.SpotLight->Color);
        light->SetIntensity(record.SpotLight->Intensity);
        light->SetRange(record.SpotLight->Range);
        light->SetSourceRadius(record.SpotLight->SourceRadius);
        light->SetInnerConeAngleDegrees(record.SpotLight->InnerConeAngle);
        light->SetOuterConeAngleDegrees(record.SpotLight->OuterConeAngle);
        light->SetConeFalloffExponent(record.SpotLight->ConeFalloff);
        light->SetCastShadows(record.SpotLight->Shadow.CastShadows);
        light->SetShadowBias(record.SpotLight->Shadow.Bias);
        light->SetShadowNormalBias(record.SpotLight->Shadow.NormalBias);
        light->SetShadowFilterRadius(record.SpotLight->Shadow.FilterRadius);
        light->SetShadowStrength(record.SpotLight->Shadow.Strength);
      }

      if (record.Mesh) {
        entity->AddComponent<MeshComponent>(record.Mesh->MeshResource,
                                            record.Mesh->TextureResource);
      }

      if (record.Material) {
        MaterialInstance material(*record.Material->Template);
        for (const auto &[name, value] : record.Material->Parameters) {
          if (!material.SetParameter(name, value)) {
            return Failure("Failed to restore material parameter '" + name +
                           "' on entity '" + record.Name + "'");
          }
        }
        entity->AddComponent<MaterialComponent>(std::move(material));
      }

      if (!record.Scripts.empty()) {
        NativeScriptComponent *scriptComponent =
            entity->AddComponent<NativeScriptComponent>();
        for (Scope<NativeScript> &script : record.Scripts)
          scriptComponent->AddScript(std::move(script));
      }
    }

    if (activeCameraUUID != Entity::NULL_UUID) {
      Entity *activeCamera = destination.FindEntity(activeCameraUUID);
      destination.m_ActiveCamera = activeCamera;
    }

    return {.Success = true};
  } catch (const std::exception &exception) {
    return Failure(exception.what());
  }
}

} // namespace Inferno
