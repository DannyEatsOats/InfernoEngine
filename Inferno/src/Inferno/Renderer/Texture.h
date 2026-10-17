#pragma once

#include <array>
#include <cstdint>
#include <vulkan/vulkan_core.h>

#include "Inferno/Renderer/DeviceContext.h"
#include "Inferno/Renderer/Image.h"
#include "Inferno/Resource/Resource.h"

namespace Inferno {
class Texture : public Resource {
public:
  explicit Texture(const std::string &id, const DeviceContext *context)
      : Resource(id), m_Context(context) {}
  ~Texture() = default;

  Texture(const Texture &) = delete;
  Texture &operator=(const Texture &) = delete;

  Texture(Texture &&other);
  Texture &operator=(Texture &&other);

  VkImage GetImage() const { return m_Image.GetImage(); }
  VkImageView GetImageView() const { return m_Image.GetView(); }
  VkSampler GetSampler() const { return m_Sampler; }

  VkDescriptorSet GetDescriptorSet() const { return m_DescriptorSet; }
  void CreateDescriptorSet(VkDescriptorPool pool, VkDescriptorSetLayout layout);
  bool UploadSolidColor(const std::array<uint8_t, 4> &rgba);

protected:
  bool DoLoad() override;
  bool DoUnLoad() override;

private:
  void CleanUp();

  void LoadFromKTX2(const std::string &filePath);
  void LoadFromFile(const std::string &filePath);
  void CreateVulkanImage(VkBuffer srcBuffer, uint32_t width, uint32_t height,
                         uint32_t mipLevels);
  void GenerateMipmaps();

private:
  const DeviceContext *m_Context = nullptr;

  Image m_Image;
  VkSampler m_Sampler = VK_NULL_HANDLE;

  VkDescriptorSet m_DescriptorSet = VK_NULL_HANDLE;
};
} // namespace Inferno
