#pragma once

#include "Inferno/ECS/Component.h"
#include "Inferno/Tools/EditorSystem.h"

namespace Inferno {
namespace UI {
void DrawTransformComponent(TransformComponent *transform,
                            TransformEditorState &transformEditorState);
void DrawCameraComponent(CameraComponent *camera);
void DrawColorComponent(ColorComponent *color);
void DrawMaterialComponent(MaterialComponent *material);
void DrawDirectionalLightComponent(DirectionalLightComponent *light);
void DrawPointLightComponent(PointLightComponent *light);
void DrawSpotLightComponent(SpotLightComponent *light);
void DrawMeshComponent(MeshComponent *mesh);

// Helpers

glm::quat EulerDegToQuat(const glm::vec3 &eulerDegrees);
bool SameOrientation(const glm::quat &a, const glm::quat &b);
float UnwrapAngleNear(float angle, float referece);
glm::vec3 UnwrapEulerNear(glm::vec3 euler, const glm::vec3 &reference);
glm::vec3 ClosestEulerRepresentation(const glm::quat &rotation,
                                     const glm::vec3 &previousEulerDegrees);
}; // namespace UI
} // namespace Inferno
