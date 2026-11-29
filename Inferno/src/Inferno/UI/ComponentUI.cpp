#include "ComponentUI.h"
#include "Inferno/ECS/Component.h"
#include "glm/gtc/type_ptr.hpp"
#include "imgui.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <pch.h>

namespace Inferno {
namespace {

MaterialParameterValue
MakeEditableMaterialValue(MaterialParameterType type,
                          const MaterialParameterValue *currentValue) {
  if (currentValue && !std::holds_alternative<std::monostate>(*currentValue)) {
    return *currentValue;
  }

  switch (type) {
  case MaterialParameterType::Float:
    return 0.0f;
  case MaterialParameterType::Float2:
    return glm::vec2(0.0f);
  case MaterialParameterType::Float3:
    return glm::vec3(0.0f);
  case MaterialParameterType::Float4:
  case MaterialParameterType::Color:
    return glm::vec4(0.0f);
  case MaterialParameterType::Int:
    return int32_t{0};
  case MaterialParameterType::UInt:
    return uint32_t{0};
  case MaterialParameterType::Bool:
    return false;
  case MaterialParameterType::Texture2D:
    return std::string{};
  }

  return std::monostate{};
}

bool DrawMaterialParameterEditor(const MaterialParameterDefinition &definition,
                                 MaterialParameterValue &value) {
  const auto &editor = definition.Editor;
  const char *label = editor.DisplayName.empty() ? definition.Name.c_str()
                                                 : editor.DisplayName.c_str();
  const bool hasRange = editor.Min.has_value() && editor.Max.has_value();
  const float minimum = hasRange ? *editor.Min : 0.0f;
  const float maximum = hasRange ? *editor.Max : 0.0f;

  switch (definition.Type) {
  case MaterialParameterType::Float: {
    float &editable = std::get<float>(value);
    return ImGui::DragFloat(label, &editable, editor.Speed, minimum, maximum);
  }
  case MaterialParameterType::Float2: {
    glm::vec2 &editable = std::get<glm::vec2>(value);
    return ImGui::DragFloat2(label, glm::value_ptr(editable), editor.Speed,
                             minimum, maximum);
  }
  case MaterialParameterType::Float3: {
    glm::vec3 &editable = std::get<glm::vec3>(value);
    return ImGui::DragFloat3(label, glm::value_ptr(editable), editor.Speed,
                             minimum, maximum);
  }
  case MaterialParameterType::Float4: {
    glm::vec4 &editable = std::get<glm::vec4>(value);
    return ImGui::DragFloat4(label, glm::value_ptr(editable), editor.Speed,
                             minimum, maximum);
  }
  case MaterialParameterType::Color: {
    glm::vec4 &editable = std::get<glm::vec4>(value);
    return ImGui::ColorEdit4(label, glm::value_ptr(editable));
  }
  case MaterialParameterType::Int: {
    int32_t &editable = std::get<int32_t>(value);
    const int32_t integerMinimum = static_cast<int32_t>(minimum);
    const int32_t integerMaximum = static_cast<int32_t>(maximum);
    return ImGui::DragScalar(label, ImGuiDataType_S32, &editable, editor.Speed,
                             hasRange ? &integerMinimum : nullptr,
                             hasRange ? &integerMaximum : nullptr);
  }
  case MaterialParameterType::UInt: {
    uint32_t &editable = std::get<uint32_t>(value);
    const uint32_t integerMinimum =
        static_cast<uint32_t>(std::max(minimum, 0.0f));
    const uint32_t integerMaximum =
        static_cast<uint32_t>(std::max(maximum, 0.0f));
    return ImGui::DragScalar(label, ImGuiDataType_U32, &editable, editor.Speed,
                             hasRange ? &integerMinimum : nullptr,
                             hasRange ? &integerMaximum : nullptr);
  }
  case MaterialParameterType::Bool: {
    bool &editable = std::get<bool>(value);
    return ImGui::Checkbox(label, &editable);
  }
  case MaterialParameterType::Texture2D: {
    constexpr size_t texturePathCapacity = 512;
    std::array<char, texturePathCapacity> buffer{};
    const std::string &editable = std::get<std::string>(value);
    const size_t copyLength =
        std::min(editable.size(), texturePathCapacity - 1);
    std::memcpy(buffer.data(), editable.data(), copyLength);
    if (ImGui::InputText(label, buffer.data(), buffer.size())) {
      value = std::string(buffer.data());
      return true;
    }
    return false;
  }
  }

  return false;
}

} // namespace

void UI::DrawTransformComponent(TransformComponent *transform,
                                TransformEditorState &transformEditorState) {
  if (!transform) {
    return;
  }

  glm::vec3 position = transform->GetPosition();
  glm::vec3 scale = transform->GetScale();

  const float labelWidth = 100.0f;

  if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::Text("Position");
    ImGui::SameLine(labelWidth);
    if (ImGui::DragFloat3("##Position", glm::value_ptr(position), 0.01f)) {
      transform->SetPosition(position);
    }

    TransformEditorState &rotationState = transformEditorState;

    const glm::quat componentRotation =
        glm::normalize(transform->GetRotation());

    if (!rotationState.Initialized) {
      rotationState.EulerDegrees =
          glm::degrees(glm::eulerAngles(componentRotation));

      rotationState.LastRotation = componentRotation;
      rotationState.Initialized = true;
    } else if (!rotationState.Editing &&
               !SameOrientation(componentRotation,
                                rotationState.LastRotation)) {
      rotationState.EulerDegrees = ClosestEulerRepresentation(
          componentRotation, rotationState.EulerDegrees);

      rotationState.LastRotation = componentRotation;
    }

    ImGui::Text("Rotation");
    ImGui::SameLine(labelWidth);
    const bool rotationChanged = ImGui::DragFloat3(
        "##Rotation", glm::value_ptr(rotationState.EulerDegrees), 0.25f);

    rotationState.Editing = ImGui::IsItemActive();

    if (rotationChanged) {
      const glm::quat editedRotation =
          EulerDegToQuat(rotationState.EulerDegrees);

      transform->SetRotation(editedRotation);

      rotationState.LastRotation = transform->GetRotation();
    }

    ImGui::Text("Scale");
    ImGui::SameLine(labelWidth);
    if (ImGui::DragFloat3("##Scale", glm::value_ptr(scale), 0.01f)) {
      transform->SetScale(scale);
    }
  }
}

void UI::DrawCameraComponent(CameraComponent *camera) {
  if (!camera)
    return;

  ImGui::PushID(camera);

  if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
    auto &cam = camera->GetCamera();
    float fov = cam.GetFOV();
    float near = cam.GetNear();
    float far = cam.GetFar();
    float aspect = cam.GetAspect();

    const float labelWidth = 100.0f;

    ImGui::Text("FOV");
    ImGui::SameLine(labelWidth);
    if (ImGui::DragFloat("##FOV", &fov)) {
      camera->SetPerspective(fov, aspect, near, far);
    }

    ImGui::Text("Near");
    ImGui::SameLine(labelWidth);
    if (ImGui::DragFloat("##Near", &near)) {
      camera->SetPerspective(fov, aspect, near, far);
    }

    ImGui::Text("Far");
    ImGui::SameLine(labelWidth);
    if (ImGui::DragFloat("##Far", &far)) {
      camera->SetPerspective(fov, aspect, near, far);
    }
  }

  ImGui::PopID();
}

void UI::DrawColorComponent(ColorComponent *color) {
  if (!color)
    return;

  ImGui::PushID(color);

  if (ImGui::CollapsingHeader("Color", ImGuiTreeNodeFlags_DefaultOpen)) {
    glm::vec4 tint = color->GetColor();
    if (ImGui::ColorEdit4("Tint", glm::value_ptr(tint))) {
      color->SetColor(tint);
    }
  }

  ImGui::PopID();
}

void UI::DrawMaterialComponent(MaterialComponent *material) {
  if (!material)
    return;

  ImGui::PushID(material);

  if (ImGui::CollapsingHeader("Material", ImGuiTreeNodeFlags_DefaultOpen)) {
    if (auto *instance = material->GetMaterialInstance()) {
      const std::string_view templateName = instance->GetTemplate().GetName();
      ImGui::Text("Template: %.*s", static_cast<int>(templateName.size()),
                  templateName.data());

      const auto &definitions =
          instance->GetTemplate().GetDescription().Parameters;
      bool hasVisibleParameters = false;
      for (size_t parameterIndex = 0; parameterIndex < definitions.size();
           ++parameterIndex) {
        const MaterialParameterDefinition &definition =
            definitions[parameterIndex];
        if (!definition.Editor.Visible) {
          continue;
        }

        hasVisibleParameters = true;
        ImGui::PushID(static_cast<int>(parameterIndex));
        ImGui::BeginDisabled(definition.Editor.ReadOnly);

        MaterialParameterValue value = MakeEditableMaterialValue(
            definition.Type, instance->GetParameter(parameterIndex));
        if (DrawMaterialParameterEditor(definition, value)) {
          instance->SetParameter(parameterIndex, std::move(value));
        }

        ImGui::SameLine();
        if (ImGui::SmallButton("Reset")) {
          instance->ResetParameter(parameterIndex);
        }

        ImGui::EndDisabled();
        ImGui::PopID();
      }

      if (hasVisibleParameters && ImGui::Button("Reset All")) {
        instance->ResetAllParameters();
      }
    } else {
      ImGui::TextUnformatted("Material instance has not been initialized yet");
    }
  }

  ImGui::PopID();
}

void UI::DrawDirectionalLightComponent(DirectionalLightComponent *light) {
  if (!light)
    return;

  ImGui::PushID(light);

  if (ImGui::CollapsingHeader("Directional Light",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    glm::vec3 color = light->GetColor();
    float intensity = light->GetIntensity();
    bool castShadows = light->GetCastShadows();
    float shadowDistance = light->GetShadowDistance();
    float shadowBias = light->GetShadowBias();
    float shadowNormalBias = light->GetShadowNormalBias();
    int shadowFilterRadius = light->GetShadowFilterRadius();
    float shadowStrength = light->GetShadowStrength();

    if (ImGui::ColorEdit3("Color", glm::value_ptr(color))) {
      light->SetColor(color);
    }

    if (ImGui::DragFloat("Intensity", &intensity, 0.05f, 0.0f, 100000.0f)) {
      light->SetIntensity(intensity);
    }

    if (ImGui::Checkbox("Cast Shadows", &castShadows)) {
      light->SetCastShadows(castShadows);
    }

    ImGui::BeginDisabled(!castShadows);

    if (ImGui::DragFloat("Shadow Coverage", &shadowDistance, 0.5f, 1.0f,
                         1000.0f)) {
      light->SetShadowDistance(shadowDistance);
    }

    if (ImGui::DragFloat("Shadow Bias", &shadowBias, 0.00001f, 0.0f, 0.1f,
                         "%.5f")) {
      light->SetShadowBias(shadowBias);
    }

    if (ImGui::DragFloat("Shadow Normal Bias", &shadowNormalBias, 0.00001f,
                         0.0f, 0.1f, "%.5f")) {
      light->SetShadowNormalBias(shadowNormalBias);
    }

    if (ImGui::SliderInt("Shadow PCF Radius", &shadowFilterRadius, 0, 3)) {
      light->SetShadowFilterRadius(shadowFilterRadius);
    }

    if (ImGui::SliderFloat("Shadow Strength", &shadowStrength, 0.0f, 1.0f)) {
      light->SetShadowStrength(shadowStrength);
    }

    ImGui::EndDisabled();
  }

  ImGui::PopID();
}

void UI::DrawPointLightComponent(PointLightComponent *light) {
  if (!light)
    return;

  ImGui::PushID(light);

  if (ImGui::CollapsingHeader("Point Light", ImGuiTreeNodeFlags_DefaultOpen)) {
    glm::vec3 color = light->GetColor();
    float intensity = light->GetIntensity();
    float range = light->GetRange();
    float sourceRadius = light->GetSourceRadius();
    bool castShadows = light->GetCastShadows();
    float shadowBias = light->GetShadowBias();
    float shadowNormalBias = light->GetShadowNormalBias();
    int shadowFilterRadius = light->GetShadowFilterRadius();
    float shadowStrength = light->GetShadowStrength();

    if (ImGui::ColorEdit3("Color", glm::value_ptr(color))) {
      light->SetColor(color);
    }

    if (ImGui::DragFloat("Intensity", &intensity, 0.05f, 0.0f, 100000.0f)) {
      light->SetIntensity(intensity);
    }

    if (ImGui::DragFloat("Range", &range, 0.1f, 0.0f, 100000.0f)) {
      light->SetRange(range);
    }

    if (ImGui::DragFloat("Source Radius", &sourceRadius, 0.01f, 0.0f, 100000.0f,
                         "%.3f")) {
      light->SetSourceRadius(sourceRadius);
    }

    if (ImGui::Checkbox("Cast Shadows", &castShadows)) {
      light->SetCastShadows(castShadows);
    }

    ImGui::BeginDisabled(!castShadows);

    if (ImGui::DragFloat("Shadow Bias", &shadowBias, 0.0001f, 0.0f, 0.1f,
                         "%.4f")) {
      light->SetShadowBias(shadowBias);
    }

    if (ImGui::DragFloat("Shadow Normal Bias", &shadowNormalBias, 0.0001f, 0.0f,
                         0.5f, "%.4f")) {
      light->SetShadowNormalBias(shadowNormalBias);
    }

    if (ImGui::SliderInt("Shadow PCF Radius", &shadowFilterRadius, 0, 3)) {
      light->SetShadowFilterRadius(shadowFilterRadius);
    }

    if (ImGui::SliderFloat("Shadow Strength", &shadowStrength, 0.0f, 1.0f)) {
      light->SetShadowStrength(shadowStrength);
    }

    ImGui::EndDisabled();
  }

  ImGui::PopID();
}

void UI::DrawSpotLightComponent(SpotLightComponent *light) {
  if (!light)
    return;

  ImGui::PushID(light);

  if (ImGui::CollapsingHeader("Spot Light", ImGuiTreeNodeFlags_DefaultOpen)) {
    glm::vec3 color = light->GetColor();
    float intensity = light->GetIntensity();
    float range = light->GetRange();
    float sourceRadius = light->GetSourceRadius();
    float innerAngle = light->GetInnerConeAngleDegrees();
    float outerAngle = light->GetOuterConeAngleDegrees();
    float coneFalloffExponent = light->GetConeFalloffExponent();
    bool castShadows = light->GetCastShadows();
    float shadowBias = light->GetShadowBias();
    float shadowNormalBias = light->GetShadowNormalBias();
    int shadowFilterRadius = light->GetShadowFilterRadius();
    float shadowStrength = light->GetShadowStrength();

    if (ImGui::ColorEdit3("Color", glm::value_ptr(color))) {
      light->SetColor(color);
    }

    if (ImGui::DragFloat("Intensity", &intensity, 0.05f, 0.0f, 100000.0f)) {
      light->SetIntensity(intensity);
    }

    if (ImGui::DragFloat("Range", &range, 0.1f, 0.0f, 100000.0f)) {
      light->SetRange(range);
    }

    if (ImGui::DragFloat("Source Radius", &sourceRadius, 0.01f, 0.0f, 100000.0f,
                         "%.3f")) {
      light->SetSourceRadius(sourceRadius);
    }

    if (ImGui::SliderFloat("Inner Angle", &innerAngle, 0.0f, outerAngle,
                           "%.1f deg")) {
      light->SetInnerConeAngleDegrees(innerAngle);
    }

    if (ImGui::SliderFloat("Outer Angle", &outerAngle, innerAngle, 89.0f,
                           "%.1f deg")) {
      light->SetOuterConeAngleDegrees(outerAngle);
    }

    if (ImGui::DragFloat("Cone Falloff", &coneFalloffExponent, 0.05f, 0.1f,
                         8.0f, "%.2f")) {
      light->SetConeFalloffExponent(coneFalloffExponent);
    }

    if (ImGui::Checkbox("Cast Shadows", &castShadows)) {
      light->SetCastShadows(castShadows);
    }

    ImGui::BeginDisabled(!castShadows);

    if (ImGui::DragFloat("Shadow Bias", &shadowBias, 0.00001f, 0.0f, 0.1f,
                         "%.5f")) {
      light->SetShadowBias(shadowBias);
    }

    if (ImGui::DragFloat("Shadow Normal Bias", &shadowNormalBias, 0.00001f,
                         0.0f, 0.1f, "%.5f")) {
      light->SetShadowNormalBias(shadowNormalBias);
    }

    if (ImGui::SliderInt("Shadow PCF Radius", &shadowFilterRadius, 0, 3)) {
      light->SetShadowFilterRadius(shadowFilterRadius);
    }

    if (ImGui::SliderFloat("Shadow Strength", &shadowStrength, 0.0f, 1.0f)) {
      light->SetShadowStrength(shadowStrength);
    }

    ImGui::EndDisabled();
  }

  ImGui::PopID();
}

void UI::DrawMeshComponent(MeshComponent *mesh) {}

// Helpers
glm::quat UI::EulerDegToQuat(const glm::vec3 &eulerDegrees) {
  const glm::vec3 eulerRadians = glm::radians(eulerDegrees);

  const glm::quat rotationX =
      glm::angleAxis(eulerRadians.x, glm::vec3(1.0f, 0.0f, 0.0f));

  const glm::quat rotationY =
      glm::angleAxis(eulerRadians.y, glm::vec3(0.0f, 1.0f, 0.0f));

  const glm::quat rotationZ =
      glm::angleAxis(eulerRadians.z, glm::vec3(0.0f, 0.0f, 1.0f));

  return glm::normalize(rotationZ * rotationY * rotationX);
}

bool UI::SameOrientation(const glm::quat &a, const glm::quat &b) {
  const glm::quat normalizedA = glm::normalize(a);
  const glm::quat normalizedB = glm::normalize(b);

  const float similarity = std::abs(glm::dot(normalizedA, normalizedB));

  return similarity >= 1.0f - 0.000001f;
}

float UI::UnwrapAngleNear(float angle, float referece) {
  return angle + 360.0f * std::round((referece - angle) / 360.0f);
}

glm::vec3 UI::UnwrapEulerNear(glm::vec3 euler, const glm::vec3 &reference) {
  euler.x = UnwrapAngleNear(euler.x, reference.x);
  euler.y = UnwrapAngleNear(euler.y, reference.y);
  euler.z = UnwrapAngleNear(euler.z, reference.z);

  return euler;
}

glm::vec3
UI::ClosestEulerRepresentation(const glm::quat &rotation,
                               const glm::vec3 &previousEulerDegrees) {
  const glm::quat normalizedRotation = glm::normalize(rotation);

  glm::vec3 primary = glm::degrees(glm::eulerAngles(normalizedRotation));

  glm::vec3 alternate{
      primary.x + 180.0f,
      180.0f - primary.y,
      primary.z + 180.0f,
  };

  primary = UnwrapEulerNear(primary, previousEulerDegrees);
  alternate = UnwrapEulerNear(alternate, previousEulerDegrees);

  const glm::vec3 primaryDifference = primary - previousEulerDegrees;

  const glm::vec3 alternateDifference = alternate - previousEulerDegrees;

  const float primaryDistanceSquared =
      glm::dot(primaryDifference, primaryDifference);

  const float alternateDistanceSquared =
      glm::dot(alternateDifference, alternateDifference);

  if (primaryDistanceSquared <= alternateDistanceSquared) {
    return primary;
  }

  return alternate;
}
} // namespace Inferno
