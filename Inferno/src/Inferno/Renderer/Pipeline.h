#pragma once

#include <vector>
#include <vulkan/vulkan_core.h>

namespace Inferno {
struct PipelineDescription {
  VkShaderModule VertexShader = VK_NULL_HANDLE;
  VkShaderModule FragmentShader = VK_NULL_HANDLE;

  VkVertexInputBindingDescription VertexBinding{};
  std::vector<VkVertexInputAttributeDescription> VertexAttributes{};

  VkPolygonMode PolygonMode = VK_POLYGON_MODE_FILL;
  VkCullModeFlags CullMode = VK_CULL_MODE_BACK_BIT;
  float LineWidth = 1.0f;

  VkBool32 DepthTest = VK_TRUE;
  VkBool32 DepthWrite = VK_TRUE;
  VkFormat DepthFormat = VK_FORMAT_UNDEFINED;
  VkBool32 DepthBias = VK_FALSE;
  float DepthBiasConstant = 0.0f;
  float DepthBiasSlope = 0.0f;

  std::vector<VkFormat> ColorFormats{};
  std::vector<VkPipelineColorBlendAttachmentState> BlendAttachments{};

  std::vector<VkDescriptorSetLayout> DescriptorSetLayouts{};
  std::vector<VkPushConstantRange> PushConstantRanges{};

  VkPrimitiveTopology Topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
};

struct Pipeline {
  VkPipeline Handle = VK_NULL_HANDLE;
  VkPipelineLayout Layout = VK_NULL_HANDLE;

public:
  void Init(VkDevice device, PipelineDescription &description);
  void Destroy(VkDevice device);
};

struct ComputePipeline {
  VkPipeline Handle = VK_NULL_HANDLE;
  VkPipelineLayout Layout = VK_NULL_HANDLE;

  void Init(VkDevice device, VkShaderModule computeShader,
            const std::vector<VkDescriptorSetLayout> &descriptorSetLayouts,
            const std::vector<VkPushConstantRange> &pushConstantRanges);
  void Destroy(VkDevice device);
};

} // namespace Inferno
