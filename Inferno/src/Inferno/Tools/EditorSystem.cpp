#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <pch.h>

#include "EditorSystem.h"
#include "Inferno/Core/Log.h"
#include "Inferno/ECS/Component.h"
#include "Inferno/ECS/Entity.h"
#include "Inferno/Events/KeyCodes.h"
#include "Inferno/Events/KeyEvent.h"
#include "Inferno/Events/MouseEvent.h"
#include "Inferno/Renderer/Renderer.h"
#include "Inferno/UI/ComponentUI.h"
#include "glm/ext.hpp"
#include "glm/ext/quaternion_trigonometric.hpp"
#include "glm/ext/vector_float3.hpp"
#include "glm/fwd.hpp"
#include "glm/geometric.hpp"
#include "glm/gtc/quaternion.hpp"
#include "glm/gtc/type_ptr.hpp"
#include "glm/trigonometric.hpp"
#include "imgui.h"
#include <ImGuizmo.h>

namespace Inferno {
void EditorSystem::StartUp(Renderer *renderer) { m_Renderer = renderer; }

void EditorSystem::ShutDown() {}

void EditorSystem::OnEvent(Event &event) {
  if (event.IsHandled()) {
    return;
  }

  EventDispatcher dispatcher(event);
  dispatcher.Dispatch<MouseButtonPressedEvent>(
      [this](MouseButtonPressedEvent &event) {
        if (event.GetMouseButton() == ENGINE_MOUSE_BUTTON_LEFT) {
          ImGuiIO &io = ImGui::GetIO();
          if (io.WantCaptureMouse) {
            return true;
          }

          if (ImGuizmo::IsOver() || ImGuizmo::IsUsing()) {
            return true;
          }

          auto optionalEntity =
              m_Renderer->PickEntity(static_cast<int32_t>(event.GetMouseX()),
                                     static_cast<int32_t>(event.GetMouseY()));

          if (optionalEntity.has_value()) {
            m_SelectedEntityID = optionalEntity.value();

            return true;
          } else {
            m_SelectedEntityID = Entity::NULL_ENTITY;
          }
        }

        return false;
      });

  dispatcher.Dispatch<KeyPressedEvent>([this](KeyPressedEvent &event) {
    if (!ImGui::GetIO().WantTextInput && !ImGuizmo::IsUsing()) {
      switch (event.GetKeyCode()) {
      case ENGINE_KEY_1:
        m_GizmoOperation = GIZMO_OPERATION::TRANSLATE;
        return true;
      case ENGINE_KEY_2:
        m_GizmoOperation = GIZMO_OPERATION::ROTATE;
        return true;
      case ENGINE_KEY_3:
        m_GizmoOperation = GIZMO_OPERATION::SCALE;
        return true;
      case ENGINE_KEY_TAB:
        if (m_GizmoSpace == GIZMO_SPACE::LOCAL)
          m_GizmoSpace = GIZMO_SPACE::WORLD;
        else
          m_GizmoSpace = GIZMO_SPACE::LOCAL;
        return true;
      default:
        return false;
      }
    }

    return false;
  });
}

void EditorSystem::Update(DeltaTime deltaTime,
                          const std::vector<Entity *> &entities,
                          const RenderCamera &camera) {
  ImGui::ShowDemoWindow();

  DrawRenderDebugPanel();
  DrawSceneHierarchy(entities);

  if (m_SelectedEntityID == Entity::NULL_ENTITY)
    return;

  auto entity =
      std::find_if(entities.begin(), entities.end(), [&](Entity *entity) {
        return entity->GetID() == m_SelectedEntityID;
      });

  if (entity == entities.end()) {
    m_TransformEditorStates.erase(m_SelectedEntityID);
    m_SelectedEntityID = Entity::NULL_ENTITY;
    return;
  }

  // We Have the right entity selected

  DrawTransformGizmos(*entity, camera);
  DrawComponentsPantel(*entity);
}

void EditorSystem::AppendDebugLines(
    const std::vector<Entity *> &entities,
    std::vector<DebugLineVertex> &debugLines) const {
  if (m_SelectedEntityID == Entity::NULL_ENTITY)
    return;

  auto entityIt =
      std::find_if(entities.begin(), entities.end(), [this](Entity *entity) {
        return entity->GetID() == m_SelectedEntityID;
      });

  if (entityIt == entities.end())
    return;

  constexpr glm::vec4 color{1.0f, 1.0f, 0.0f, 1.0f};

  // Camera Frustum
  auto *camera = (*entityIt)->GetComponent<CameraComponent>();
  if (camera) {
    const glm::mat4 view = camera->GetViewMatrix();
    const glm::mat4 projection = camera->GetProjectionMatrix();
    const glm::mat4 inverseViewProjection = glm::inverse(projection * view);

    constexpr float visualizationDistance = 2.0f;
    const glm::vec4 projectedDistance =
        projection * glm::vec4(0.0f, 0.0f, -visualizationDistance, 1.0f);
    const float farNdcDepth = projectedDistance.z / projectedDistance.w;

    const std::array<glm::vec4, 8> ndcCorners = {
        glm::vec4{-1.0f, -1.0f, 0.0f, 1.0f},
        glm::vec4{1.0f, -1.0f, 0.0f, 1.0f},
        glm::vec4{1.0f, 1.0f, 0.0f, 1.0f},
        glm::vec4{-1.0f, 1.0f, 0.0f, 1.0f},
        glm::vec4{-1.0f, -1.0f, farNdcDepth, 1.0f},
        glm::vec4{1.0f, -1.0f, farNdcDepth, 1.0f},
        glm::vec4{1.0f, 1.0f, farNdcDepth, 1.0f},
        glm::vec4{-1.0f, 1.0f, farNdcDepth, 1.0f},
    };

    std::array<glm::vec3, 8> corners;
    for (size_t i = 0; i < corners.size(); ++i) {
      const glm::vec4 world = inverseViewProjection * ndcCorners[i];
      corners[i] = glm::vec3(world) / world.w;
    }

    constexpr uint32_t edges[][2] = {
        {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
        {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7},
    };

    debugLines.reserve(debugLines.size() + std::size(edges) * 2);

    for (const auto &[a, b] : edges) {
      debugLines.push_back({.Position = corners[a], .Color = color});
      debugLines.push_back({.Position = corners[b], .Color = color});
    }
  }

  // Directional Light Debug
  auto *directionalLight =
      (*entityIt)->GetComponent<DirectionalLightComponent>();
  if (directionalLight) {
    auto *transform = (*entityIt)->GetComponent<TransformComponent>();
    const glm::vec3 origin = transform->GetPosition();
    const glm::vec3 direction = glm::normalize(
        transform->GetRotation() * glm::vec3(0.0f, 0.0f, -1.0f));

    const glm::vec3 reference =
        std::abs(glm::dot(direction, glm::vec3(0.0f, 1.0f, 0.0f))) > 0.99f
            ? glm::vec3(1.0f, 0.0f, 0.0f)
            : glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::vec3 right = glm::normalize(glm::cross(direction, reference));
    const glm::vec3 up = glm::normalize(glm::cross(right, direction));

    constexpr float discRadius = 0.35f;
    constexpr float rayOffset = 0.28f;
    constexpr float rayLength = 1.5f;
    constexpr float arrowLength = 0.24f;
    constexpr float arrowWidth = 0.1f;

    AppendCircle(debugLines, origin, right, up, discRadius, 24, color);

    constexpr uint32_t sunRayCount = 8;
    for (uint32_t i = 0; i < sunRayCount; ++i) {
      const float angle = 2.0f * M_PI * i / sunRayCount;
      const glm::vec3 radialDirection =
          right * std::cos(angle) + up * std::sin(angle);

      debugLines.push_back({origin + radialDirection * discRadius, color});
      debugLines.push_back(
          {origin + radialDirection * (discRadius + 0.15f), color});
    }

    const std::array<glm::vec3, 5> rayOffsets = {
        glm::vec3(0.0f), right * rayOffset, -right * rayOffset,
        up * rayOffset,  -up * rayOffset,
    };

    for (const glm::vec3 &offset : rayOffsets) {
      const glm::vec3 rayStart = origin + offset;
      const glm::vec3 rayEnd = rayStart + direction * rayLength;
      const glm::vec3 arrowBase = rayEnd - direction * arrowLength;

      debugLines.push_back({rayStart, color});
      debugLines.push_back({rayEnd, color});

      debugLines.push_back({rayEnd, color});
      debugLines.push_back({arrowBase + right * arrowWidth, color});
      debugLines.push_back({rayEnd, color});
      debugLines.push_back({arrowBase - right * arrowWidth, color});
      debugLines.push_back({rayEnd, color});
      debugLines.push_back({arrowBase + up * arrowWidth, color});
      debugLines.push_back({rayEnd, color});
      debugLines.push_back({arrowBase - up * arrowWidth, color});
    }
  }

  // Point Light Debug
  auto *pointLight = (*entityIt)->GetComponent<PointLightComponent>();
  if (pointLight) {
    auto *transform = (*entityIt)->GetComponent<TransformComponent>();
    const glm::vec3 position = transform->GetPosition();
    const float sourceRadius = pointLight->GetSourceRadius();

    AppendCircle(debugLines, position, {1.0f, 0.0f, 0.0f},
                 {0.0f, 1.0f, 0.0f}, sourceRadius, 16, color);
    AppendCircle(debugLines, position, {1.0f, 0.0f, 0.0f},
                 {0.0f, 0.0f, 1.0f}, sourceRadius, 16, color);
    AppendCircle(debugLines, position, {0.0f, 1.0f, 0.0f},
                 {0.0f, 0.0f, 1.0f}, sourceRadius, 16, color);

    AppendCircle(debugLines, position, {1.0f, 0.0f, 0.0f},
                 {0.0f, 1.0f, 0.0f}, pointLight->GetRange(), 32, color);

    AppendCircle(debugLines, position, {1.0f, 0.0f, 0.0f},
                 {0.0f, 0.0f, 1.0f}, pointLight->GetRange(), 32, color);

    AppendCircle(debugLines, position, {0.0f, 1.0f, 0.0f},
                 {0.0f, 0.0f, 1.0f}, pointLight->GetRange(), 32, color);
  }

  // Spot Light Debug
  auto *spotLight = (*entityIt)->GetComponent<SpotLightComponent>();
  if (spotLight) {
    auto *transform = (*entityIt)->GetComponent<TransformComponent>();
    glm::vec3 direction =
        glm::normalize(transform->GetRotation() * glm::vec3(0.0f, -1.0f, 0.0f));

    glm::vec3 reference =
        std::abs(glm::dot(direction, glm::vec3(0.0f, 1.0f, 0.0f))) > 0.99f
            ? glm::vec3(1.0f, 0.0f, 0.0f)
            : glm::vec3(0.0f, 1.0f, 0.0f);

    glm::vec3 right = glm::normalize(glm::cross(direction, reference));
    glm::vec3 up = glm::normalize(glm::cross(right, direction));

    const glm::vec3 apex = transform->GetPosition();
    const float range = spotLight->GetRange();
    const float innerAngle =
        glm::radians(spotLight->GetInnerConeAngleDegrees());
    const float outerAngle =
        glm::radians(spotLight->GetOuterConeAngleDegrees());

    AppendCircle(debugLines, apex, right, up, spotLight->GetSourceRadius(), 16,
                 color);

    const glm::vec3 innerCenter =
        apex + direction * (range * std::cos(innerAngle));
    const glm::vec3 outerCenter =
        apex + direction * (range * std::cos(outerAngle));
    const float innerRadius = range * std::sin(innerAngle);
    const float outerRadius = range * std::sin(outerAngle);

    AppendCircle(debugLines, innerCenter, right, up, innerRadius, 32, color);
    AppendCircle(debugLines, outerCenter, right, up, outerRadius, 32, color);

    for (uint32_t i = 0; i < 8; ++i) {
      float angleRad = i * 2 * M_PI / 8;
      glm::vec3 rimPoint =
          outerCenter + right * std::cos(angleRad) * outerRadius +
          up * std::sin(angleRad) * outerRadius;

      debugLines.push_back({apex, color});
      debugLines.push_back({rimPoint, color});
    }

    debugLines.push_back({apex, {spotLight->GetColor(), 1.0f}});
    debugLines.push_back(
        {apex + direction * range, {spotLight->GetColor(), 1.0f}});
  }
}

void EditorSystem::DrawRenderDebugPanel() {
  constexpr const char *viewNames[] = {
      "Lit", "Albedo", "Normals", "Metallic", "Roughness", "Depth", "Entity ID",
  };

  ImGui::Begin("Render Debug");

  int selectedView = static_cast<int>(m_GBufferDebugView);
  if (ImGui::Combo("GBuffer View", &selectedView, viewNames,
                   static_cast<int>(std::size(viewNames)))) {
    m_GBufferDebugView = static_cast<GBufferDebugView>(selectedView);
  }

  ImGui::DragFloat("Exposure", &m_Exposure, 0.05f, 0.01f, 20.0f, "%.2f");

  ImGui::End();
}

void EditorSystem::DrawSceneHierarchy(const std::vector<Entity *> &entities) {
  ImGui::Begin("Scene Hierarchy");

  for (auto entity : entities) {
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth |
                               ImGuiTreeNodeFlags_OpenOnArrow |
                               ImGuiTreeNodeFlags_OpenOnDoubleClick;

    if (m_SelectedEntityID == entity->GetID()) {
      flags |= ImGuiTreeNodeFlags_Selected;
    }

    ImGui::PushID(entity->GetID());
    bool isOpen = ImGui::TreeNodeEx(entity->GetName().data(), flags);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
      m_SelectedEntityID = entity->GetID();
    }

    if (isOpen) {
      ImGui::TreePop();
    }
    ImGui::PopID();
  }

  ImGui::End();
}

void EditorSystem::DrawComponentsPantel(Entity *entity) {
  ImGui::Begin("Components");

  // Drawing Components
  if (auto *transform = entity->GetComponent<TransformComponent>()) {
    UI::DrawTransformComponent(transform,
                               m_TransformEditorStates[m_SelectedEntityID]);
  }

  if (auto *camera = entity->GetComponent<CameraComponent>()) {
    UI::DrawCameraComponent(camera);
  }

  if (auto *color = entity->GetComponent<ColorComponent>()) {
    UI::DrawColorComponent(color);
  }

  if (auto *material = entity->GetComponent<MaterialComponent>()) {
    UI::DrawMaterialComponent(material);
  }

  if (auto *light = entity->GetComponent<DirectionalLightComponent>()) {
    UI::DrawDirectionalLightComponent(light);
  }

  if (auto *light = entity->GetComponent<PointLightComponent>()) {
    UI::DrawPointLightComponent(light);
  }

  if (auto *light = entity->GetComponent<SpotLightComponent>()) {
    UI::DrawSpotLightComponent(light);
  }

  ImGui::End();
}

void EditorSystem::DrawTransformGizmos(Entity *entity,
                                       const RenderCamera &camera) {
  if (!entity)
    return;

  auto *transform = entity->GetComponent<TransformComponent>();
  if (!transform) {
    INFERNO_LOG_WARN("Entity {} {} has no TransformComponent, wth.",
                     entity->GetID(), entity->GetName());
    return;
  }

  ImGuizmo::OPERATION operation = ImGuizmo::TRANSLATE;

  switch (m_GizmoOperation) {
  case Inferno::GIZMO_OPERATION::TRANSLATE:
    operation = ImGuizmo::TRANSLATE;
    break;
  case Inferno::GIZMO_OPERATION::ROTATE:
    operation = ImGuizmo::ROTATE;
    break;
  case Inferno::GIZMO_OPERATION::SCALE:
    operation = ImGuizmo::SCALE;
    break;
  }

  ImGuizmo::MODE mode =
      (m_GizmoSpace == GIZMO_SPACE::LOCAL) ? ImGuizmo::LOCAL : ImGuizmo::WORLD;

  // World scaling is not that useful so we are keeping it at LOCAL. Might
  // change later IDK
  if (operation == ImGuizmo::SCALE) {
    mode = ImGuizmo::LOCAL;
  }

  glm::mat4 view = camera.View;
  glm::mat4 proj = camera.Proj;
  glm::mat4 model = transform->GetTransformmatrix();

  // ImGuizmo does internal flipping already so we gotta flip back (then flip
  // again in Renderer lmao)
  proj[1][1] *= -1;

  ImGuiViewport *viewport = ImGui::GetMainViewport();

  ImGuizmo::SetOrthographic(false);
  ImGuizmo::SetDrawlist(ImGui::GetForegroundDrawList());

  ImGuizmo::SetRect(viewport->Pos.x, viewport->Pos.y, viewport->Size.x,
                    viewport->Size.y);

  const bool modified =
      ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(proj),
                           operation, mode, glm::value_ptr(model));

  if (!modified)
    return;

  glm::vec3 position;
  glm::quat rotation;
  glm::vec3 scale;
  glm::vec3 skew;
  glm::vec4 perspective;

  if (!glm::decompose(model, scale, rotation, position, skew, perspective)) {
    return;
  }

  transform->SetPosition(position);
  transform->SetRotation(glm::normalize(rotation));
  transform->SetScale(scale);
}

void EditorSystem::AppendCircle(std::vector<DebugLineVertex> &debugLines,
                                const glm::vec3 &center, const glm::vec3 &axisA,
                                const glm::vec3 &axisB, float radius,
                                uint32_t segmentCount,
                                const glm::vec4 &color) const {
  constexpr float TWO_PI = 2 * M_PI;

  for (uint32_t i = 0; i < segmentCount; ++i) {
    float angle0 = TWO_PI * i / segmentCount;
    float angle1 = TWO_PI * (i + 1) / segmentCount;

    glm::vec3 point0 =
        center + radius * (cos(angle0) * axisA + sin(angle0) * axisB);
    glm::vec3 point1 =
        center + radius * (cos(angle1) * axisA + sin(angle1) * axisB);

    debugLines.push_back({point0, color});
    debugLines.push_back({point1, color});
  }
}
} // namespace Inferno
