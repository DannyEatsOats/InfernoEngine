#include "Inferno/Renderer/Material/BuiltInMaterialTemplates.h"

namespace Inferno::BuiltInMaterialTemplates {

MaterialTemplateDescription CreateStandardPBR() {
  MaterialTemplateDescription description{
      .Name = std::string(StandardPBRName),
      .ShaderID = "gbuffer",
      .RenderDomain = MaterialRenderDomain::DeferredOpaque,
      .PipelineState =
          {
              .CullMode = MaterialCullMode::Back,
              .BlendMode = MaterialBlendMode::Opaque,
              .Topology = MaterialPrimitiveTopology::TriangleList,
              .DepthTest = true,
              .DepthWrite = true,
          },
  };

  description.Parameters = {
      {
          .Name = "BaseColor",
          .Type = MaterialParameterType::Color,
          .DefaultValue = glm::vec4(1.0f),
          .Editor = {.DisplayName = "Base Color"},
      },
      {
          .Name = "AlbedoTexture",
          .Type = MaterialParameterType::Texture2D,
          .DefaultValue = std::string("builtin://white"),
          .Editor = {.Visible = false},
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
          .DefaultValue = 0.7f,
          .Editor = {.Speed = 0.01f, .Min = 0.0f, .Max = 1.0f},
      },
  };

  return description;
}

} // namespace Inferno::BuiltInMaterialTemplates
