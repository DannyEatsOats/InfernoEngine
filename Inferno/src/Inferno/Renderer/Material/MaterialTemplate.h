#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

#include <glm/glm.hpp>

namespace Inferno {

// Describes where a material participates in the renderer. Transparent
// materials are intentionally separate from the deferred opaque pass because
// they require the lit scene color and depth for effects such as refraction.
enum class MaterialRenderDomain : uint8_t {
  DeferredOpaque,
  ForwardTransparent,
};

enum class MaterialCullMode : uint8_t {
  None,
  Front,
  Back,
};

enum class MaterialBlendMode : uint8_t {
  Opaque,
  Alpha,
  PremultipliedAlpha,
  Additive,
};

enum class MaterialPrimitiveTopology : uint8_t {
  TriangleList,
  TriangleStrip,
  LineList,
};

struct MaterialPipelineState {
  MaterialCullMode CullMode = MaterialCullMode::Back;
  MaterialBlendMode BlendMode = MaterialBlendMode::Opaque;
  MaterialPrimitiveTopology Topology = MaterialPrimitiveTopology::TriangleList;
  bool DepthTest = true;
  bool DepthWrite = true;
};

enum class MaterialVertexAttribute : uint8_t {
  Position,
  Normal,
  Color,
  TexCoord0,
  Tangent,
};

struct MaterialVertexAttributeRequirement {
  MaterialVertexAttribute Attribute = MaterialVertexAttribute::Position;
  uint32_t Location = 0;
  bool Required = true;
};

enum class MaterialParameterType : uint8_t {
  Float,
  Float2,
  Float3,
  Float4,
  Color,
  Int,
  UInt,
  Bool,
  Texture2D,
};

using MaterialParameterValue =
    std::variant<std::monostate, float, glm::vec2, glm::vec3, glm::vec4,
                 int32_t, uint32_t, bool, std::string>;

bool IsMaterialParameterValueCompatible(MaterialParameterType type,
                                        const MaterialParameterValue &value);

struct MaterialParameterDefinition {
  std::string Name;
  MaterialParameterType Type = MaterialParameterType::Float;
  MaterialParameterValue DefaultValue = 0.0f;
  struct EditorSettings {
    bool Visible = true;
    bool ReadOnly = false;
    std::string DisplayName;
    float Speed = 0.01f;
    std::optional<float> Min;
    std::optional<float> Max;
  } Editor;
};

// Set 2 contains renderer-owned scene resources. Set 3 is reserved for
// resources that do not fit the ordinary material parameter block, such as
// simulation buffers supplied by the game.
enum class MaterialCustomResourceType : uint8_t {
  SampledTexture2D,
  SampledTextureCube,
  UniformBuffer,
  StorageBuffer,
  StorageImage2D,
};

struct MaterialCustomResourceDefinition {
  std::string Name;
  MaterialCustomResourceType Type =
      MaterialCustomResourceType::SampledTexture2D;
  uint32_t Binding = 0;
};

// Engine/custom-shader ABI. These values are shared rules, not renderer state;
// later shader reflection will validate SPIR-V against them before a Vulkan
// pipeline is created. Each declared material parameter occupies the slot at
// the same index in a uvec4[MaxMaterialParameters] GPU block. Float and vector
// components use their IEEE-754 bit patterns; int, uint, and bool use integer
// values. Texture slots are descriptor-backed and have zero inline data.
struct MaterialShaderContract {
  // Version 5 adds point-light cube-array shadows to the renderer-owned scene
  // descriptor set.
  static constexpr uint32_t Version = 5;
  static constexpr uint32_t MaxMaterialParameters = 16;
  static constexpr uint32_t MaxSpotShadowMaps = 8;
  static constexpr uint32_t MaxPointShadowMaps = 4;

  static constexpr uint32_t FrameDescriptorSet = 0;
  static constexpr uint32_t MaterialDescriptorSet = 1;
  static constexpr uint32_t SceneDescriptorSet = 2;
  static constexpr uint32_t CustomDescriptorSet = 3;

  static constexpr uint32_t ScenePointLightBufferBinding = 0;
  static constexpr uint32_t SceneSpotLightBufferBinding = 1;
  static constexpr uint32_t SceneTilePointLightCountBinding = 2;
  static constexpr uint32_t SceneTilePointLightIndexBinding = 3;
  static constexpr uint32_t SceneTileSpotLightCountBinding = 4;
  static constexpr uint32_t SceneTileSpotLightIndexBinding = 5;
  static constexpr uint32_t SceneDirectionalShadowDataBinding = 6;
  static constexpr uint32_t SceneDirectionalShadowMapBinding = 7;
  static constexpr uint32_t SceneSpotShadowDataBinding = 8;
  static constexpr uint32_t SceneSpotShadowMapBinding = 9;
  static constexpr uint32_t ScenePointShadowDataBinding = 10;
  static constexpr uint32_t ScenePointShadowMapBinding = 11;

  static constexpr uint32_t PointLightStrideBytes = 80;
  static constexpr uint32_t SpotLightStrideBytes = 96;

  static constexpr uint32_t PositionLocation = 0;
  static constexpr uint32_t NormalLocation = 1;
  static constexpr uint32_t ColorLocation = 2;
  static constexpr uint32_t TexCoord0Location = 3;
  static constexpr uint32_t TangentLocation = 4;

  static constexpr uint32_t GBufferAlbedoMetallicLocation = 0;
  static constexpr uint32_t GBufferNormalRoughnessLocation = 1;
  static constexpr uint32_t GBufferEntityIDLocation = 2;
  static constexpr uint32_t ForwardColorLocation = 0;
  static constexpr uint32_t ForwardEntityIDLocation = 1;
};

struct MaterialTemplateDescription {
  std::string Name;
  std::string ShaderID;
  uint32_t ShaderContractVersion = MaterialShaderContract::Version;
  MaterialRenderDomain RenderDomain = MaterialRenderDomain::DeferredOpaque;
  MaterialPipelineState PipelineState{};

  std::vector<MaterialVertexAttributeRequirement> VertexAttributes{
      {MaterialVertexAttribute::Position,
       MaterialShaderContract::PositionLocation, true},
      {MaterialVertexAttribute::Normal, MaterialShaderContract::NormalLocation,
       true},
      {MaterialVertexAttribute::Color, MaterialShaderContract::ColorLocation,
       true},
      {MaterialVertexAttribute::TexCoord0,
       MaterialShaderContract::TexCoord0Location, true},
  };

  std::vector<MaterialParameterDefinition> Parameters;
  std::vector<MaterialCustomResourceDefinition> CustomResources;
};

enum class MaterialTemplateValidationErrorCode : uint8_t {
  MissingName,
  MissingShaderID,
  UnsupportedShaderContract,
  InvalidRenderDomainState,
  MissingPositionAttribute,
  DuplicateVertexAttribute,
  DuplicateVertexLocation,
  InvalidVertexLocation,
  MissingParameterName,
  DuplicateParameterName,
  InvalidParameterDefault,
  InvalidParameterEditorSettings,
  TooManyParameters,
  MissingCustomResourceName,
  DuplicateShaderResourceName,
  DuplicateCustomResourceBinding,
};

struct MaterialTemplateValidationError {
  MaterialTemplateValidationErrorCode Code;
  std::string Message;
};

struct MaterialTemplateValidationResult {
  std::vector<MaterialTemplateValidationError> Errors;

  bool IsValid() const { return Errors.empty(); }
  explicit operator bool() const { return IsValid(); }
};

class MaterialTemplate {
public:
  explicit MaterialTemplate(MaterialTemplateDescription description);

  MaterialTemplate(const MaterialTemplate &) = delete;
  MaterialTemplate &operator=(const MaterialTemplate &) = delete;
  MaterialTemplate(MaterialTemplate &&) noexcept = default;
  MaterialTemplate &operator=(MaterialTemplate &&) noexcept = default;

  const MaterialTemplateDescription &GetDescription() const {
    return m_Description;
  }

  std::string_view GetName() const { return m_Description.Name; }
  std::string_view GetShaderID() const { return m_Description.ShaderID; }
  MaterialRenderDomain GetRenderDomain() const {
    return m_Description.RenderDomain;
  }

  const MaterialTemplateValidationResult &GetValidation() const {
    return m_Validation;
  }

  bool IsValid() const { return m_Validation.IsValid(); }

  std::optional<size_t> FindParameterIndex(std::string_view name) const;

  static MaterialTemplateValidationResult
  Validate(const MaterialTemplateDescription &description);

private:
  MaterialTemplateDescription m_Description;
  MaterialTemplateValidationResult m_Validation;
  std::unordered_map<std::string, size_t> m_ParameterIndices;
};

} // namespace Inferno
