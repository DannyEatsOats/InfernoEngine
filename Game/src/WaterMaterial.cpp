#include "WaterMaterial.h"

#include <glm/glm.hpp>

namespace GameContent {

Inferno::MaterialTemplateDescription CreateOceanWaterMaterial() {
  using namespace Inferno;

  MaterialTemplateDescription description{
      .Name = std::string(OceanWaterMaterialName),
      .ShaderID = "water",
      .RenderDomain = MaterialRenderDomain::ForwardTransparent,
      .PipelineState =
          {
              .CullMode = MaterialCullMode::Back,
              .BlendMode = MaterialBlendMode::Alpha,
              .Topology = MaterialPrimitiveTopology::TriangleList,
              .DepthTest = true,
              .DepthWrite = false,
          },
  };

  description.Parameters = {
      {
          .Name = "WaterColor",
          .Type = MaterialParameterType::Color,
          .DefaultValue = glm::vec4(0.015f, 0.18f, 0.30f, 1.0f),
          .Editor = {.DisplayName = "Water Color"},
      },
      {
          .Name = "Metallic",
          .Type = MaterialParameterType::Float,
          .DefaultValue = 0.0f,
          .Editor = {.Speed = 0.01f, .Min = 0.0f, .Max = 1.0f},
      },
      {
          .Name = "Roughness",
          .Type = MaterialParameterType::Float,
          .DefaultValue = 0.12f,
          .Editor = {.Speed = 0.01f, .Min = 0.02f, .Max = 1.0f},
      },
      {
          .Name = "Steepness",
          .Type = MaterialParameterType::Float,
          .DefaultValue = 0.65f,
          .Editor = {.Speed = 0.01f, .Min = 0.0f, .Max = 0.95f},
      },
      {
          .Name = "TimeScale",
          .Type = MaterialParameterType::Float,
          .DefaultValue = 1.0f,
          .Editor = {.DisplayName = "Time Scale",
                     .Speed = 0.01f,
                     .Min = 0.0f,
                     .Max = 4.0f},
      },
      {
          .Name = "Wave0",
          .Type = MaterialParameterType::Float4,
          .DefaultValue = glm::vec4(1.0f, 0.0f, 4.0f, 0.16f),
          .Editor = {.DisplayName = "Wave 0: Dir XY, Length, Amplitude",
                     .Speed = 0.01f},
      },
      {
          .Name = "Wave1",
          .Type = MaterialParameterType::Float4,
          .DefaultValue = glm::vec4(0.8f, 0.6f, 2.5f, 0.09f),
          .Editor = {.DisplayName = "Wave 1: Dir XY, Length, Amplitude",
                     .Speed = 0.01f},
      },
      {
          .Name = "Wave2",
          .Type = MaterialParameterType::Float4,
          .DefaultValue = glm::vec4(-0.4f, 0.9f, 1.5f, 0.05f),
          .Editor = {.DisplayName = "Wave 2: Dir XY, Length, Amplitude",
                     .Speed = 0.01f},
      },
      {
          .Name = "Wave3",
          .Type = MaterialParameterType::Float4,
          .DefaultValue = glm::vec4(-0.9f, -0.3f, 0.8f, 0.025f),
          .Editor = {.DisplayName = "Wave 3: Dir XY, Length, Amplitude",
                     .Speed = 0.01f},
      },
      {
          .Name = "Gravity",
          .Type = MaterialParameterType::Float,
          .DefaultValue = 9.81f,
          .Editor = {.Speed = 0.05f, .Min = 0.01f, .Max = 30.0f},
      },
      {
          .Name = "RippleSettings",
          .Type = MaterialParameterType::Float4,
          .DefaultValue = glm::vec4(0.7f, 0.28f, 1.0f, 0.025f),
          .Editor = {
              .DisplayName =
                  "Ripples: Strength, Length, Speed, Amplitude/Length",
              .Speed = 0.005f,
          },
      },
      {
          .Name = "RippleWindDirection",
          .Type = MaterialParameterType::Float2,
          .DefaultValue = glm::vec2(1.0f, 0.25f),
          .Editor = {.DisplayName = "Ripple Wind Direction",
                     .Speed = 0.01f,
                     .Min = -1.0f,
                     .Max = 1.0f},
      },
      {
          .Name = "RippleSharpness",
          .Type = MaterialParameterType::Float,
          .DefaultValue = 2.0f,
          .Editor = {.DisplayName = "Ripple Sharpness",
                     .Speed = 0.05f,
                     .Min = 1.0f,
                     .Max = 6.0f},
      },
      {
          .Name = "Opacity",
          .Type = MaterialParameterType::Float,
          .DefaultValue = 0.65f,
          .Editor = {.Speed = 0.01f, .Min = 0.0f, .Max = 1.0f},
      },
  };

  return description;
}

} // namespace GameContent
