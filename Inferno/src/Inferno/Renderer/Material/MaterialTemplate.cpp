#include "Inferno/Renderer/Material/MaterialTemplate.h"

#include <cmath>
#include <unordered_set>
#include <utility>

namespace Inferno {

namespace {

uint32_t GetContractLocation(MaterialVertexAttribute attribute) {
  switch (attribute) {
  case MaterialVertexAttribute::Position:
    return MaterialShaderContract::PositionLocation;
  case MaterialVertexAttribute::Normal:
    return MaterialShaderContract::NormalLocation;
  case MaterialVertexAttribute::Color:
    return MaterialShaderContract::ColorLocation;
  case MaterialVertexAttribute::TexCoord0:
    return MaterialShaderContract::TexCoord0Location;
  case MaterialVertexAttribute::Tangent:
    return MaterialShaderContract::TangentLocation;
  }

  return 0;
}

void AddError(MaterialTemplateValidationResult &result,
              MaterialTemplateValidationErrorCode code, std::string message) {
  result.Errors.push_back({code, std::move(message)});
}

} // namespace

bool IsMaterialParameterValueCompatible(MaterialParameterType type,
                                        const MaterialParameterValue &value) {
  if (std::holds_alternative<std::monostate>(value)) {
    return true;
  }

  switch (type) {
  case MaterialParameterType::Float:
    return std::holds_alternative<float>(value);
  case MaterialParameterType::Float2:
    return std::holds_alternative<glm::vec2>(value);
  case MaterialParameterType::Float3:
    return std::holds_alternative<glm::vec3>(value);
  case MaterialParameterType::Float4:
  case MaterialParameterType::Color:
    return std::holds_alternative<glm::vec4>(value);
  case MaterialParameterType::Int:
    return std::holds_alternative<int32_t>(value);
  case MaterialParameterType::UInt:
    return std::holds_alternative<uint32_t>(value);
  case MaterialParameterType::Bool:
    return std::holds_alternative<bool>(value);
  case MaterialParameterType::Texture2D:
    return std::holds_alternative<std::string>(value);
  }

  return false;
}

static_assert(MaterialShaderContract::FrameDescriptorSet !=
              MaterialShaderContract::MaterialDescriptorSet);
static_assert(MaterialShaderContract::FrameDescriptorSet !=
              MaterialShaderContract::SceneDescriptorSet);
static_assert(MaterialShaderContract::FrameDescriptorSet !=
              MaterialShaderContract::CustomDescriptorSet);
static_assert(MaterialShaderContract::MaterialDescriptorSet !=
              MaterialShaderContract::SceneDescriptorSet);
static_assert(MaterialShaderContract::MaterialDescriptorSet !=
              MaterialShaderContract::CustomDescriptorSet);
static_assert(MaterialShaderContract::SceneDescriptorSet !=
              MaterialShaderContract::CustomDescriptorSet);

static_assert(MaterialShaderContract::GBufferAlbedoMetallicLocation !=
              MaterialShaderContract::GBufferNormalRoughnessLocation);
static_assert(MaterialShaderContract::GBufferAlbedoMetallicLocation !=
              MaterialShaderContract::GBufferEntityIDLocation);
static_assert(MaterialShaderContract::GBufferNormalRoughnessLocation !=
              MaterialShaderContract::GBufferEntityIDLocation);

MaterialTemplate::MaterialTemplate(MaterialTemplateDescription description)
    : m_Description(std::move(description)),
      m_Validation(Validate(m_Description)) {
  if (!m_Validation) {
    return;
  }

  for (size_t parameterIndex = 0;
       parameterIndex < m_Description.Parameters.size(); ++parameterIndex) {
    m_ParameterIndices.emplace(m_Description.Parameters[parameterIndex].Name,
                               parameterIndex);
  }
}

std::optional<size_t>
MaterialTemplate::FindParameterIndex(std::string_view name) const {
  auto parameterIt = m_ParameterIndices.find(std::string(name));
  if (parameterIt == m_ParameterIndices.end()) {
    return std::nullopt;
  }

  return parameterIt->second;
}

MaterialTemplateValidationResult
MaterialTemplate::Validate(const MaterialTemplateDescription &description) {
  MaterialTemplateValidationResult result;

  if (description.Name.empty()) {
    AddError(result, MaterialTemplateValidationErrorCode::MissingName,
             "Material template name must not be empty");
  }

  if (description.ShaderID.empty()) {
    AddError(result, MaterialTemplateValidationErrorCode::MissingShaderID,
             "Material template shader ID must not be empty");
  }

  if (description.ShaderContractVersion != MaterialShaderContract::Version) {
    AddError(result,
             MaterialTemplateValidationErrorCode::UnsupportedShaderContract,
             "Material template uses an unsupported shader contract version");
  }

  if (description.RenderDomain == MaterialRenderDomain::DeferredOpaque &&
      (description.PipelineState.BlendMode != MaterialBlendMode::Opaque ||
       !description.PipelineState.DepthTest ||
       !description.PipelineState.DepthWrite)) {
    AddError(result,
             MaterialTemplateValidationErrorCode::InvalidRenderDomainState,
             "Deferred opaque materials require opaque blending, depth testing, "
             "and depth writes");
  }

  if (description.RenderDomain == MaterialRenderDomain::ForwardTransparent &&
      (description.PipelineState.BlendMode == MaterialBlendMode::Opaque ||
       !description.PipelineState.DepthTest ||
       description.PipelineState.DepthWrite)) {
    AddError(result,
             MaterialTemplateValidationErrorCode::InvalidRenderDomainState,
             "Forward transparent materials require transparent blending, depth "
             "testing, and disabled depth writes");
  }

  std::unordered_set<MaterialVertexAttribute> vertexAttributes;
  std::unordered_set<uint32_t> vertexLocations;
  bool hasRequiredPosition = false;

  for (const auto &attribute : description.VertexAttributes) {
    if (!vertexAttributes.insert(attribute.Attribute).second) {
      AddError(result,
               MaterialTemplateValidationErrorCode::DuplicateVertexAttribute,
               "Material template contains a duplicate vertex attribute");
    }

    if (!vertexLocations.insert(attribute.Location).second) {
      AddError(result,
               MaterialTemplateValidationErrorCode::DuplicateVertexLocation,
               "Material template contains a duplicate vertex location");
    }

    if (attribute.Location != GetContractLocation(attribute.Attribute)) {
      AddError(result,
               MaterialTemplateValidationErrorCode::InvalidVertexLocation,
               "Vertex attribute location does not match the shader contract");
    }

    if (attribute.Attribute == MaterialVertexAttribute::Position &&
        attribute.Required) {
      hasRequiredPosition = true;
    }
  }

  if (!hasRequiredPosition) {
    AddError(result,
             MaterialTemplateValidationErrorCode::MissingPositionAttribute,
             "Material templates require position at vertex location 0");
  }

  std::unordered_set<std::string> shaderResourceNames;

  if (description.Parameters.size() >
      MaterialShaderContract::MaxMaterialParameters) {
    AddError(result, MaterialTemplateValidationErrorCode::TooManyParameters,
             "Material template exceeds the shader contract parameter limit");
  }

  for (const auto &parameter : description.Parameters) {
    if (parameter.Name.empty()) {
      AddError(result,
               MaterialTemplateValidationErrorCode::MissingParameterName,
               "Material parameter name must not be empty");
    } else if (!shaderResourceNames.insert(parameter.Name).second) {
      AddError(result,
               MaterialTemplateValidationErrorCode::DuplicateParameterName,
               "Material template contains a duplicate parameter name: " +
                   parameter.Name);
    }

    if (!IsMaterialParameterValueCompatible(parameter.Type,
                                            parameter.DefaultValue)) {
      AddError(result,
               MaterialTemplateValidationErrorCode::InvalidParameterDefault,
               "Default value type does not match material parameter: " +
                   parameter.Name);
    }

    const auto &editor = parameter.Editor;
    if (!std::isfinite(editor.Speed) || editor.Speed <= 0.0f ||
        (editor.Min && !std::isfinite(*editor.Min)) ||
        (editor.Max && !std::isfinite(*editor.Max)) ||
        (editor.Min && editor.Max && *editor.Min > *editor.Max)) {
      AddError(
          result,
          MaterialTemplateValidationErrorCode::InvalidParameterEditorSettings,
          "Material parameter has invalid editor settings: " +
              parameter.Name);
    }
  }

  std::unordered_set<uint32_t> customResourceBindings;
  for (const auto &resource : description.CustomResources) {
    if (resource.Name.empty()) {
      AddError(result,
               MaterialTemplateValidationErrorCode::MissingCustomResourceName,
               "Custom material resource name must not be empty");
    } else if (!shaderResourceNames.insert(resource.Name).second) {
      AddError(
          result,
          MaterialTemplateValidationErrorCode::DuplicateShaderResourceName,
          "Material parameter and custom resource names must be unique: " +
              resource.Name);
    }

    if (!customResourceBindings.insert(resource.Binding).second) {
      AddError(
          result,
          MaterialTemplateValidationErrorCode::DuplicateCustomResourceBinding,
          "Material template contains a duplicate custom resource binding");
    }
  }

  return result;
}

} // namespace Inferno
