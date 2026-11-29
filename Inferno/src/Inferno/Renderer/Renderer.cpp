#include "Inferno/Renderer/Shader.h"
#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#include "Inferno/Core/Engine.h"
#include "Inferno/Core/Log.h"
#include "Inferno/Core/Memory.h"
#include "Inferno/ECS/Entity.h"
#include "Inferno/Renderer/Image.h"
#include "Inferno/Renderer/Material/BuiltInMaterialTemplates.h"
#include "Inferno/Renderer/Material/MaterialInstance.h"
#include "Inferno/Renderer/Mesh.h"
#include "Inferno/Renderer/Pipeline.h"
#include "Inferno/Renderer/Vertices.h"
#include "Inferno/Renderer/VulkanUtils.h"
#include "glm/ext/matrix_float4x4.hpp"
#include "glm/matrix.hpp"
#include "tracy/Tracy.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <pch.h>
#include <stdexcept>
#include <unordered_map>
#include <vector>
#include <volk/volk.h>
#include <vulkan/vulkan_core.h>

#include "Inferno/ECS/Component.h"
#include "Inferno/Resource/ResourceManager.h"
#include "PushConstants.h"
#include "Renderer.h"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/glm.hpp>

namespace Inferno {
namespace {

static_assert(sizeof(PointLightData) ==
              MaterialShaderContract::PointLightStrideBytes);
static_assert(sizeof(SpotLightData) ==
              MaterialShaderContract::SpotLightStrideBytes);

uint32_t FloatBits(float value) { return std::bit_cast<uint32_t>(value); }

glm::uvec4 PackMaterialParameter(const MaterialParameterValue &value) {
  glm::uvec4 packed(0u);

  if (const auto *scalar = std::get_if<float>(&value)) {
    packed.x = FloatBits(*scalar);
  } else if (const auto *vector = std::get_if<glm::vec2>(&value)) {
    packed.x = FloatBits(vector->x);
    packed.y = FloatBits(vector->y);
  } else if (const auto *vector = std::get_if<glm::vec3>(&value)) {
    packed.x = FloatBits(vector->x);
    packed.y = FloatBits(vector->y);
    packed.z = FloatBits(vector->z);
  } else if (const auto *vector = std::get_if<glm::vec4>(&value)) {
    packed.x = FloatBits(vector->x);
    packed.y = FloatBits(vector->y);
    packed.z = FloatBits(vector->z);
    packed.w = FloatBits(vector->w);
  } else if (const auto *integer = std::get_if<int32_t>(&value)) {
    packed.x = static_cast<uint32_t>(*integer);
  } else if (const auto *integer = std::get_if<uint32_t>(&value)) {
    packed.x = *integer;
  } else if (const auto *boolean = std::get_if<bool>(&value)) {
    packed.x = *boolean ? 1u : 0u;
  }

  // Texture parameters are represented by descriptor bindings rather than
  // inline data. Their slot remains zero until generic texture slots are
  // introduced into the material descriptor contract.
  return packed;
}

} // namespace

void Renderer::UpdateDirectionalShadowData(const RenderWorld &renderWorld,
                                           const RenderView &view) {
  m_DirectionalShadowData = DirectionalShadowData{};

  if (!renderWorld.DirectionalLights.empty()) {
    const DirectionalLightData &light = renderWorld.DirectionalLights.front();
    if (light.ShadowSettings.x < 0.5f) {
      m_Frames[m_FrameIndex].DirectionalShadowBuffer->Update(
          &m_DirectionalShadowData, sizeof(m_DirectionalShadowData));
      return;
    }

    const glm::mat4 inverseView = glm::inverse(view.Camera.View);
    const glm::vec3 cameraPosition = glm::vec3(inverseView[3]);
    const glm::vec3 cameraForward = glm::normalize(
        glm::vec3(inverseView * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));
    const glm::vec3 lightDirection = glm::normalize(glm::vec3(light.Direction));

    const float shadowExtent = glm::max(light.ShadowSettings.y, 1.0f);
    const float shadowDepth = glm::max(shadowExtent * 3.0f, 20.0f);
    const glm::vec3 shadowCenter =
        cameraPosition + cameraForward * (shadowExtent * 0.4f);
    const glm::vec3 lightPosition =
        shadowCenter - lightDirection * (shadowDepth * 0.5f);
    const glm::vec3 up =
        std::abs(glm::dot(lightDirection, glm::vec3(0.0f, 1.0f, 0.0f))) > 0.99f
            ? glm::vec3(1.0f, 0.0f, 0.0f)
            : glm::vec3(0.0f, 1.0f, 0.0f);

    const glm::mat4 lightView = glm::lookAt(lightPosition, shadowCenter, up);
    glm::mat4 lightProjection =
        glm::ortho(-shadowExtent, shadowExtent, -shadowExtent, shadowExtent,
                   0.1f, shadowDepth);
    lightProjection[1][1] *= -1.0f;

    m_DirectionalShadowData.ViewProjection = lightProjection * lightView;
    m_DirectionalShadowData.Settings =
        glm::vec4(1.0f, 1.0f / DIRECTIONAL_SHADOW_RESOLUTION,
                  light.ShadowSettings.z, light.ShadowSettings.w);
    m_DirectionalShadowData.FilterSettings = light.ShadowFilterSettings;
  }

  m_Frames[m_FrameIndex].DirectionalShadowBuffer->Update(
      &m_DirectionalShadowData, sizeof(m_DirectionalShadowData));
}

void Renderer::StartUp(ResourceManager *resourceManager, GUISystem *guiSystem) {
  m_ResourceManager = resourceManager;
  m_GUISystem = guiSystem;

  CreateGBufferImages();
  CreateHDRSceneColorImages();
  CreateSelectionMaskImages();
  CreateTextureDescriptorResources();
  CreateMaterialShaderResources();
  CreateGBufferPipeline();
  CreateLightBuffers();
  CreateTiledLightCullingBuffers();
  CreateDirectionalShadowResources();
  CreateSpotShadowResources();
  CreatePointShadowResources();
  CreateGBufferDescriptorResources();
  CreateTransparentSceneDescriptorResources();
  CreateGBufferDebugPipeline();
  CreateDeferredLightingPipeline();
  CreateTiledLightCullingPipeline();
  CreateToneMappingDescriptorResources();
  CreateToneMappingPipeline();
  CreateGridPipeline();
  CreateDirectionalShadowPipeline();
  CreateOutlineDescriptorResources();
  CreateSelectionMaskPipeline();
  CreateOutlinePipeline();
  CreateDebugLinePipeline();
  AllocateCommandBuffer();
  CreateSyncObjects();
  // TODO: SET CAMERA
}

void Renderer::ShutDown() {
  if (m_Context && m_Context->Device != VK_NULL_HANDLE) {
    vkDeviceWaitIdle(m_Context->Device);

    for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
      vkDestroyFence(m_Context->Device, m_Frames[i].DrawFence, nullptr);
    }

    size_t swapchanSize = m_Context->Swapchain.Images.size();
    for (size_t i = 0; i < swapchanSize; ++i) {
      vkDestroySemaphore(m_Context->Device, m_RenderFinishedSemaphores[i],
                         nullptr);
    }

    for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
      vkDestroySemaphore(m_Context->Device,
                         m_Frames[i].PresentCompleteSemaphore, nullptr);
    }

    vkDestroyDescriptorSetLayout(m_Context->Device,
                                 m_TextureDescriptorSetLayout, nullptr);

    vkDestroyDescriptorPool(m_Context->Device, m_TextureDescriptorPool,
                            nullptr);

    for (VkDescriptorPool pool : m_MaterialDescriptorPools) {
      vkDestroyDescriptorPool(m_Context->Device, pool, nullptr);
    }
    vkDestroyDescriptorPool(m_Context->Device, m_MaterialFrameDescriptorPool,
                            nullptr);
    vkDestroyDescriptorSetLayout(m_Context->Device,
                                 m_MaterialDescriptorSetLayout, nullptr);
    vkDestroyDescriptorSetLayout(m_Context->Device,
                                 m_MaterialFrameDescriptorSetLayout, nullptr);

    vkDestroySampler(m_Context->Device, m_GBufferSampler, nullptr);
    vkDestroySampler(m_Context->Device, m_DirectionalShadowSampler, nullptr);
    vkDestroySampler(m_Context->Device, m_PointShadowSampler, nullptr);
    vkDestroyDescriptorSetLayout(m_Context->Device,
                                 m_GBufferDescriptorSetLayout, nullptr);
    vkDestroyDescriptorPool(m_Context->Device, m_GBufferDescriptorPool,
                            nullptr);

    vkDestroyDescriptorSetLayout(
        m_Context->Device, m_TransparentSceneDescriptorSetLayout, nullptr);
    vkDestroyDescriptorPool(m_Context->Device, m_TransparentSceneDescriptorPool,
                            nullptr);

    vkDestroySampler(m_Context->Device, m_ToneMappingSampler, nullptr);
    vkDestroyDescriptorSetLayout(m_Context->Device,
                                 m_ToneMappingDescriptorSetLayout, nullptr);
    vkDestroyDescriptorPool(m_Context->Device, m_ToneMappingDescriptorPool,
                            nullptr);

    vkDestroySampler(m_Context->Device, m_OutlineSampler, nullptr);

    vkDestroyDescriptorSetLayout(m_Context->Device,
                                 m_OutlineDescriptorSetLayout, nullptr);
    vkDestroyDescriptorPool(m_Context->Device, m_OutlineDescriptorPool,
                            nullptr);

    for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
      m_Frames[i].GeometryBuffer = GBuffer{};
      m_Frames[i].SceneColor = HDRSceneColor{};
      m_Frames[i].SelectionMask = Image{};
      m_Frames[i].DirectionalShadowMap = Image{};
      m_Frames[i].SpotShadowMaps = Image{};
      m_Frames[i].PointShadowMaps = Image{};
      m_Frames[i].DirectionalShadowBuffer.reset();
      m_Frames[i].SpotShadowBuffer.reset();
      m_Frames[i].PointShadowBuffer.reset();
      m_Frames[i].PointLightBuffer.reset();
      m_Frames[i].SpotLightBuffer.reset();
      m_Frames[i].MaterialFrameBuffer.reset();
      m_Frames[i].MaterialBuffer.reset();
      m_Frames[i].TilePointLightCounts.reset();
      m_Frames[i].TilePointLightIndices.reset();
      m_Frames[i].TileSpotLightCounts.reset();
      m_Frames[i].TileSpotLightIndices.reset();
    }

    for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
      m_DebugLineVertexBuffers[i].reset();
    }

    m_DebugLinePipeline.Destroy(m_Context->Device);
    m_OutlinePipeline.Destroy(m_Context->Device);
    m_SelectionMaskPipeline.Destroy(m_Context->Device);
    m_DirectionalShadowPipeline.Destroy(m_Context->Device);
    m_GridPipeline.Destroy(m_Context->Device);
    m_ToneMappingPipeline.Destroy(m_Context->Device);
    m_TiledLightCullingPipeline.Destroy(m_Context->Device);
    m_DeferredLightingPipeline.Destroy(m_Context->Device);
    m_GBufferDebugPipeline.Destroy(m_Context->Device);
    for (auto &[materialTemplate, pipeline] : m_GBufferPipelines) {
      pipeline->Destroy(m_Context->Device);
    }
    m_GBufferPipelines.clear();
    for (auto &[materialTemplate, pipeline] : m_TransparentPipelines) {
      pipeline->Destroy(m_Context->Device);
    }
    m_TransparentPipelines.clear();
    m_MaterialUploadData.clear();
    m_PointLightUploadData.clear();
    m_SpotLightUploadData.clear();
  }
}

void Renderer::Render(const RenderWorld &renderWorld, const RenderView &view) {
  ZoneScopedN("Renderer Render");

  if (m_Resized) {
    Resize();
  }

  m_ActiveCamera = view.Camera;

  bool success = true;

  if (vkWaitForFences(m_Context->Device, 1, &m_Frames[m_FrameIndex].DrawFence,
                      VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
    throw std::runtime_error("Failed to Wait on Draw Fence");
  }

  if (vkResetDescriptorPool(m_Context->Device,
                            m_MaterialDescriptorPools[m_FrameIndex],
                            0) != VK_SUCCESS) {
    throw std::runtime_error("Failed to reset material descriptor pool");
  }

  UpdateDirectionalShadowData(renderWorld, view);
  UpdateSpotShadowData(renderWorld);
  UpdatePointShadowData(renderWorld);
  UpdateMaterialShaderData(renderWorld, view);
  UpdateLightBuffers(renderWorld);
  PrepareGBufferPipelines(renderWorld);
  PrepareTransparentPipelines(renderWorld);

  if (HasRenderFeature(view.Features, RenderFeature::DEBUG_LINES) &&
      !view.DebugLines.empty()) {
    UpdateDebugLineBuffer(view.DebugLines);
  }

  {
    ZoneScopedN("FelRobban a Fing");
    auto [result, imageIndex] = m_Context->AcquireNextImage(
        m_Frames[m_FrameIndex].PresentCompleteSemaphore);
    m_ImageIndex = imageIndex;

    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
      SignalResize();
      return;
    } else if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
      throw std::runtime_error("Failed to acquire swapchain image!");
    }
    vkResetFences(m_Context->Device, 1, &m_Frames[m_FrameIndex].DrawFence);
  }

  // Draw Frame
  {
    FrameData &frame = BeginFrame();

    if (HasRenderFeature(view.Features, RenderFeature::SCENE)) {
      if (view.GBufferView == GBufferDebugView::LIT)
        RecordDirectionalShadowPass(frame, renderWorld);
      if (view.GBufferView == GBufferDebugView::LIT)
        RecordSpotShadowPass(frame, renderWorld);
      if (view.GBufferView == GBufferDebugView::LIT)
        RecordPointShadowPass(frame, renderWorld);

      RecordGBufferPass(frame, renderWorld);

      if (view.GBufferView == GBufferDebugView::LIT) {
        RecordTiledLightCullingPass(frame, renderWorld, view);
        RecordDeferredLightingPass(frame, renderWorld, view);
        RecordTransparentPass(frame, renderWorld);
        RecordToneMappingPass(frame, view);
      } else {
        RecordGBufferDebugPass(frame, view);
      }

      if (HasRenderFeature(view.Features, RenderFeature::GRID))
        RecordGridPass(frame, view);
    }

    if (HasRenderFeature(view.Features, RenderFeature::DEBUG_LINES) &&
        !view.DebugLines.empty())
      RecordDebugLinePass(frame, view);

    if (HasRenderFeature(view.Features, RenderFeature::SELECTION_OUTLINE))
      RecordSelectionMaskPass(frame, renderWorld, view);

    if (HasRenderFeature(view.Features, RenderFeature::SELECTION_OUTLINE))
      RecordOutlinePass(frame, view);

    if (HasRenderFeature(view.Features, RenderFeature::IMGUI)) {
      m_GUISystem->RenderGUI(frame.CommandBuffer,
                             m_Context->Swapchain.ImageViews[m_ImageIndex],
                             m_Context->Swapchain.Extent);
    }

    EndFrame(frame);
  }

  VkPipelineStageFlags waitDstStageMask =
      VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;

  VkSubmitInfo submitInfo{
      .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
      .waitSemaphoreCount = 1,
      .pWaitSemaphores = &m_Frames[m_FrameIndex].PresentCompleteSemaphore,
      .pWaitDstStageMask = &waitDstStageMask,
      .commandBufferCount = 1,
      .pCommandBuffers = &m_Frames[m_FrameIndex].CommandBuffer,
      .signalSemaphoreCount = 1,
      .pSignalSemaphores = &m_RenderFinishedSemaphores[m_ImageIndex],
  };

  if (vkQueueSubmit(m_Context->GraphicsQueue, 1, &submitInfo,
                    m_Frames[m_FrameIndex].DrawFence) != VK_SUCCESS) {
    throw std::runtime_error("Failed To Submit To Graphics Queue");
  }

  VkPresentInfoKHR presentInfo{
      .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
      .waitSemaphoreCount = 1,
      .pWaitSemaphores = &m_RenderFinishedSemaphores[m_ImageIndex],
      .swapchainCount = 1,
      .pSwapchains = &m_Context->Swapchain.Handle,
      .pImageIndices = &m_ImageIndex,
  };

  VkResult presentResult =
      vkQueuePresentKHR(m_Context->PresentQueue, &presentInfo);
  if (presentResult == VK_ERROR_OUT_OF_DATE_KHR ||
      presentResult == VK_SUBOPTIMAL_KHR) {
    SignalResize();
  } else if (presentResult != VK_SUCCESS) {
    throw std::runtime_error("Failed To Submit To Present Queue");
  }

  m_FrameIndex = (m_FrameIndex + 1) % MAX_FRAMES_IN_FLIGHT;
}

void Renderer::WaitIdle() const {
  if (m_Context && m_Context->Device != VK_NULL_HANDLE) {
    vkDeviceWaitIdle(m_Context->Device);
  }
}

void Renderer::CreateGBufferImages() {
  ImageSpec albedoMetallicSpec{
      .Width = m_Context->Swapchain.Extent.width,
      .Height = m_Context->Swapchain.Extent.height,
      .MipLevels = 1,
      .Format = GBuffer::AlbedoMetallicFormat,
      .Usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
      .Aspect = VK_IMAGE_ASPECT_COLOR_BIT,
  };

  ImageSpec normalRoughnessSpec{
      .Width = m_Context->Swapchain.Extent.width,
      .Height = m_Context->Swapchain.Extent.height,
      .MipLevels = 1,
      .Format = GBuffer::NormalRoughnessFormat,
      .Usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
      .Aspect = VK_IMAGE_ASPECT_COLOR_BIT,
  };

  ImageSpec depthImageSpec{
      .Width = m_Context->Swapchain.Extent.width,
      .Height = m_Context->Swapchain.Extent.height,
      .MipLevels = 1,
      .Format = GBuffer::DepthFormat,
      .Usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
               VK_IMAGE_USAGE_SAMPLED_BIT,
      .Aspect = VK_IMAGE_ASPECT_DEPTH_BIT,
  };

  ImageSpec pickingImageSpec{
      .Width = m_Context->Swapchain.Extent.width,
      .Height = m_Context->Swapchain.Extent.height,
      .MipLevels = 1,
      .Format = GBuffer::EntityIDFormat,
      .Usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
               VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
      .Aspect = VK_IMAGE_ASPECT_COLOR_BIT,
  };

  for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
    GBuffer &gbuffer = m_Frames[i].GeometryBuffer;
    gbuffer.AlbedoMetallic = Image(m_Context, albedoMetallicSpec);
    gbuffer.NormalRoughness = Image(m_Context, normalRoughnessSpec);
    gbuffer.Depth = Image(m_Context, depthImageSpec);
    gbuffer.EntityID = Image(m_Context, pickingImageSpec);
  }
}

void Renderer::CreateHDRSceneColorImages() {
  ImageSpec sceneColorSpec{
      .Width = m_Context->Swapchain.Extent.width,
      .Height = m_Context->Swapchain.Extent.height,
      .MipLevels = 1,
      .Format = HDRSceneColor::Format,
      .Usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
      .Aspect = VK_IMAGE_ASPECT_COLOR_BIT,
  };

  for (FrameData &frame : m_Frames)
    frame.SceneColor.Color = Image(m_Context, sceneColorSpec);
}

void Renderer::CreateSelectionMaskImages() {
  ImageSpec selectionMaskSpec{
      .Width = m_Context->Swapchain.Extent.width,
      .Height = m_Context->Swapchain.Extent.height,
      .MipLevels = 1,
      .Format = GBuffer::EntityIDFormat,
      .Usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
      .Aspect = VK_IMAGE_ASPECT_COLOR_BIT,
  };

  for (FrameData &frame : m_Frames)
    frame.SelectionMask = Image(m_Context, selectionMaskSpec);
}

void Renderer::CreateDirectionalShadowResources() {
  ImageSpec shadowMapSpec{
      .Width = DIRECTIONAL_SHADOW_RESOLUTION,
      .Height = DIRECTIONAL_SHADOW_RESOLUTION,
      .MipLevels = 1,
      .Format = GBuffer::DepthFormat,
      .Usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
               VK_IMAGE_USAGE_SAMPLED_BIT,
      .Aspect = VK_IMAGE_ASPECT_DEPTH_BIT,
  };

  for (FrameData &frame : m_Frames) {
    frame.DirectionalShadowMap = Image(m_Context, shadowMapSpec);
    frame.DirectionalShadowBuffer =
        MakeScope<UniformBuffer>(m_Context, sizeof(DirectionalShadowData));
  }

  VkSamplerCreateInfo samplerInfo{
      .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
      .magFilter = VK_FILTER_NEAREST,
      .minFilter = VK_FILTER_NEAREST,
      .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
      .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
      .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
      .compareEnable = VK_TRUE,
      .compareOp = VK_COMPARE_OP_LESS_OR_EQUAL,
      .minLod = 0.0f,
      .maxLod = 0.0f,
      .borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE,
  };

  if (vkCreateSampler(m_Context->Device, &samplerInfo, nullptr,
                      &m_DirectionalShadowSampler) != VK_SUCCESS) {
    throw std::runtime_error("Failed to create directional shadow sampler");
  }
}

void Renderer::CreateSpotShadowResources() {
  ImageSpec shadowMapSpec{
      .Width = SPOT_SHADOW_RESOLUTION,
      .Height = SPOT_SHADOW_RESOLUTION,
      .MipLevels = 1,
      .Format = GBuffer::DepthFormat,
      .Usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
               VK_IMAGE_USAGE_SAMPLED_BIT,
      .Aspect = VK_IMAGE_ASPECT_DEPTH_BIT,
      .ArrayLayers = MAX_SPOT_SHADOWS,
      .ViewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY,
      .CreateLayerViews = true,
  };

  for (FrameData &frame : m_Frames) {
    frame.SpotShadowMaps = Image(m_Context, shadowMapSpec);
    frame.SpotShadowBuffer =
        MakeScope<UniformBuffer>(m_Context, sizeof(SpotShadowData));
  }
}

void Renderer::CreatePointShadowResources() {
  ImageSpec shadowMapSpec{
      .Width = POINT_SHADOW_RESOLUTION,
      .Height = POINT_SHADOW_RESOLUTION,
      .MipLevels = 1,
      .Format = GBuffer::DepthFormat,
      .Usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
               VK_IMAGE_USAGE_SAMPLED_BIT,
      .Aspect = VK_IMAGE_ASPECT_DEPTH_BIT,
      .ArrayLayers = MAX_POINT_SHADOWS * 6,
      .ViewType = VK_IMAGE_VIEW_TYPE_CUBE_ARRAY,
      .CreateLayerViews = true,
      .Flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT,
  };

  for (FrameData &frame : m_Frames) {
    frame.PointShadowMaps = Image(m_Context, shadowMapSpec);
    frame.PointShadowBuffer =
        MakeScope<UniformBuffer>(m_Context, sizeof(PointShadowData));
  }

  const VkSamplerCreateInfo samplerInfo{
      .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
      .magFilter = VK_FILTER_NEAREST,
      .minFilter = VK_FILTER_NEAREST,
      .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .compareEnable = VK_TRUE,
      .compareOp = VK_COMPARE_OP_LESS_OR_EQUAL,
      .minLod = 0.0f,
      .maxLod = 0.0f,
  };
  if (vkCreateSampler(m_Context->Device, &samplerInfo, nullptr,
                      &m_PointShadowSampler) != VK_SUCCESS) {
    throw std::runtime_error("Failed to create point shadow sampler");
  }
}

void Renderer::CreateLightBuffers() {
  constexpr VkDeviceSize pointLightBufferSize =
      MAX_POINT_LIGHTS * sizeof(PointLightData);
  constexpr VkDeviceSize spotLightBufferSize =
      MAX_SPOT_LIGHTS * sizeof(SpotLightData);

  for (FrameData &frame : m_Frames) {
    frame.PointLightBuffer =
        MakeScope<StorageBuffer>(m_Context, pointLightBufferSize);
    frame.SpotLightBuffer =
        MakeScope<StorageBuffer>(m_Context, spotLightBufferSize);
  }
}

void Renderer::CreateTiledLightCullingBuffers() {
  m_LightTileCountX =
      (m_Context->Swapchain.Extent.width + LIGHT_TILE_SIZE - 1) /
      LIGHT_TILE_SIZE;
  m_LightTileCountY =
      (m_Context->Swapchain.Extent.height + LIGHT_TILE_SIZE - 1) /
      LIGHT_TILE_SIZE;

  const VkDeviceSize tileCount =
      static_cast<VkDeviceSize>(m_LightTileCountX) * m_LightTileCountY;
  const VkDeviceSize countBufferSize = tileCount * sizeof(uint32_t);
  const VkDeviceSize indexBufferSize =
      tileCount * MAX_POINT_LIGHTS_PER_TILE * sizeof(uint32_t);
  const VkDeviceSize spotIndexBufferSize =
      tileCount * MAX_SPOT_LIGHTS_PER_TILE * sizeof(uint32_t);

  for (FrameData &frame : m_Frames) {
    frame.TilePointLightCounts = MakeScope<Buffer>(
        m_Context, countBufferSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    frame.TilePointLightIndices = MakeScope<Buffer>(
        m_Context, indexBufferSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    frame.TileSpotLightCounts = MakeScope<Buffer>(
        m_Context, countBufferSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    frame.TileSpotLightIndices = MakeScope<Buffer>(
        m_Context, spotIndexBufferSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  }
}

void Renderer::CreateTextureDescriptorResources() {
  VkDescriptorSetLayoutBinding samplerLayoutbinding{
      .binding = 0,
      .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
      .pImmutableSamplers = nullptr,
  };

  VkDescriptorSetLayoutCreateInfo descSetLayoutInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
      .bindingCount = 1,
      .pBindings = &samplerLayoutbinding,
  };

  if (vkCreateDescriptorSetLayout(m_Context->Device, &descSetLayoutInfo,
                                  nullptr, &m_TextureDescriptorSetLayout) !=
      VK_SUCCESS) {
    throw std::runtime_error("Failed To Create Texture Descriptor Set Layout");
  }

  VkDescriptorPoolSize poolSize{
      .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = 1000,
  };

  VkDescriptorPoolCreateInfo poolInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
      .flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
      .maxSets = 1000,
      .poolSizeCount = 1,
      .pPoolSizes = &poolSize,
  };

  if (vkCreateDescriptorPool(m_Context->Device, &poolInfo, nullptr,
                             &m_TextureDescriptorPool) != VK_SUCCESS) {
    throw std::runtime_error("Failed to create Texture Descriptor Pool");
  }
}

void Renderer::CreateMaterialShaderResources() {
  VkDescriptorSetLayoutBinding frameBinding{
      .binding = 0,
      .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  VkDescriptorSetLayoutCreateInfo frameLayoutInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
      .bindingCount = 1,
      .pBindings = &frameBinding,
  };
  if (vkCreateDescriptorSetLayout(m_Context->Device, &frameLayoutInfo, nullptr,
                                  &m_MaterialFrameDescriptorSetLayout) !=
      VK_SUCCESS) {
    throw std::runtime_error("Failed to create material frame set layout");
  }

  VkDescriptorPoolSize framePoolSize{
      .type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
      .descriptorCount = MAX_FRAMES_IN_FLIGHT,
  };
  VkDescriptorPoolCreateInfo framePoolInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
      .maxSets = MAX_FRAMES_IN_FLIGHT,
      .poolSizeCount = 1,
      .pPoolSizes = &framePoolSize,
  };
  if (vkCreateDescriptorPool(m_Context->Device, &framePoolInfo, nullptr,
                             &m_MaterialFrameDescriptorPool) != VK_SUCCESS) {
    throw std::runtime_error("Failed to create material frame descriptor pool");
  }

  std::array<VkDescriptorSetLayout, MAX_FRAMES_IN_FLIGHT> frameLayouts;
  frameLayouts.fill(m_MaterialFrameDescriptorSetLayout);
  VkDescriptorSetAllocateInfo frameAllocateInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
      .descriptorPool = m_MaterialFrameDescriptorPool,
      .descriptorSetCount = MAX_FRAMES_IN_FLIGHT,
      .pSetLayouts = frameLayouts.data(),
  };
  if (vkAllocateDescriptorSets(m_Context->Device, &frameAllocateInfo,
                               m_MaterialFrameDescriptorSets.data()) !=
      VK_SUCCESS) {
    throw std::runtime_error(
        "Failed to allocate material frame descriptor sets");
  }

  std::array<VkDescriptorSetLayoutBinding, 2> materialBindings{
      VkDescriptorSetLayoutBinding{
          .binding = 0,
          .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
          .descriptorCount = 1,
          .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
      },
      VkDescriptorSetLayoutBinding{
          .binding = 1,
          .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
          .descriptorCount = 1,
          .stageFlags =
              VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
      },
  };
  VkDescriptorSetLayoutCreateInfo materialLayoutInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
      .bindingCount = static_cast<uint32_t>(materialBindings.size()),
      .pBindings = materialBindings.data(),
  };
  if (vkCreateDescriptorSetLayout(m_Context->Device, &materialLayoutInfo,
                                  nullptr, &m_MaterialDescriptorSetLayout) !=
      VK_SUCCESS) {
    throw std::runtime_error("Failed to create material descriptor set layout");
  }

  constexpr VkDeviceSize materialBufferSize =
      sizeof(GPUMaterialData) * MAX_RENDER_OBJECTS;
  for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
    FrameData &frame = m_Frames[i];
    frame.MaterialFrameBuffer =
        MakeScope<UniformBuffer>(m_Context, sizeof(MaterialFrameData));
    frame.MaterialBuffer =
        MakeScope<StorageBuffer>(m_Context, materialBufferSize);

    VkDescriptorBufferInfo frameBufferInfo{
        .buffer = frame.MaterialFrameBuffer->Get(),
        .offset = 0,
        .range = sizeof(MaterialFrameData),
    };
    VkWriteDescriptorSet frameWrite{
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_MaterialFrameDescriptorSets[i],
        .dstBinding = 0,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
        .pBufferInfo = &frameBufferInfo,
    };
    vkUpdateDescriptorSets(m_Context->Device, 1, &frameWrite, 0, nullptr);

    std::array<VkDescriptorPoolSize, 2> materialPoolSizes{
        VkDescriptorPoolSize{
            .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            .descriptorCount = MAX_RENDER_OBJECTS,
        },
        VkDescriptorPoolSize{
            .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .descriptorCount = MAX_RENDER_OBJECTS,
        },
    };
    VkDescriptorPoolCreateInfo materialPoolInfo{
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = MAX_RENDER_OBJECTS,
        .poolSizeCount = static_cast<uint32_t>(materialPoolSizes.size()),
        .pPoolSizes = materialPoolSizes.data(),
    };
    if (vkCreateDescriptorPool(m_Context->Device, &materialPoolInfo, nullptr,
                               &m_MaterialDescriptorPools[i]) != VK_SUCCESS) {
      throw std::runtime_error("Failed to create material descriptor pool");
    }
  }

  m_MaterialUploadData.reserve(MAX_RENDER_OBJECTS);
}

void Renderer::CreateGBufferPipeline() {
  const MaterialTemplate *standardTemplate =
      m_ResourceManager->GetMaterialTemplateRegistry().Find(
          BuiltInMaterialTemplates::StandardPBRName);
  if (!standardTemplate) {
    throw std::runtime_error("StandardPBR material template is not registered");
  }

  GetOrCreateGBufferPipeline(*standardTemplate);
}

const MaterialTemplate *
Renderer::ResolveMaterialTemplate(const RenderObject &object) const {
  if (object.Material) {
    return &object.Material->GetTemplate();
  }

  return m_ResourceManager->GetMaterialTemplateRegistry().Find(
      BuiltInMaterialTemplates::StandardPBRName);
}

void Renderer::PrepareGBufferPipelines(const RenderWorld &renderWorld) {
  for (const RenderObject &object : renderWorld.OpaqueObjects) {
    const MaterialTemplate *materialTemplate = ResolveMaterialTemplate(object);
    if (!materialTemplate) {
      throw std::runtime_error(
          "Render object has no material and StandardPBR is unavailable");
    }

    if (materialTemplate->GetRenderDomain() ==
        MaterialRenderDomain::DeferredOpaque) {
      GetOrCreateGBufferPipeline(*materialTemplate);
    }
  }
}

Pipeline &
Renderer::GetOrCreateGBufferPipeline(const MaterialTemplate &materialTemplate) {
  const auto existingPipeline = m_GBufferPipelines.find(&materialTemplate);
  if (existingPipeline != m_GBufferPipelines.end()) {
    return *existingPipeline->second;
  }

  if (!materialTemplate.IsValid()) {
    throw std::runtime_error(
        "Cannot create a pipeline for an invalid material");
  }
  if (materialTemplate.GetRenderDomain() !=
      MaterialRenderDomain::DeferredOpaque) {
    throw std::runtime_error(
        "G-buffer pipelines require a deferred opaque material");
  }

  const MaterialTemplateDescription &materialDescription =
      materialTemplate.GetDescription();
  if (!materialDescription.CustomResources.empty()) {
    throw std::runtime_error(
        "Custom descriptor set 2 resources are not implemented yet");
  }

  auto *shader = m_ResourceManager->Load<Shader>(
      std::string(materialTemplate.GetShaderID()));
  if (!shader) {
    throw std::runtime_error("Failed to load material shader: " +
                             std::string(materialTemplate.GetShaderID()));
  }

  auto meshVertex = MeshVertex::GetLayout();

  VkCullModeFlags cullMode = VK_CULL_MODE_BACK_BIT;
  switch (materialDescription.PipelineState.CullMode) {
  case MaterialCullMode::None:
    cullMode = VK_CULL_MODE_NONE;
    break;
  case MaterialCullMode::Front:
    cullMode = VK_CULL_MODE_FRONT_BIT;
    break;
  case MaterialCullMode::Back:
    cullMode = VK_CULL_MODE_BACK_BIT;
    break;
  }

  VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  switch (materialDescription.PipelineState.Topology) {
  case MaterialPrimitiveTopology::TriangleList:
    topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    break;
  case MaterialPrimitiveTopology::TriangleStrip:
    topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    break;
  case MaterialPrimitiveTopology::LineList:
    topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    break;
  }

  VkPipelineColorBlendAttachmentState materialBlendAttachment{
      .blendEnable = VK_FALSE,
      .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
  };

  VkPipelineColorBlendAttachmentState entityIDBlendAttachment{
      .blendEnable = VK_FALSE,
      .colorWriteMask = VK_COLOR_COMPONENT_R_BIT,
  };

  VkPushConstantRange pushConstantRange{
      .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
      .offset = 0,
      .size = sizeof(MaterialObjectPushConstants),
  };

  PipelineDescription description{
      .VertexShader = shader->GetVertexShaderModule(),
      .FragmentShader = shader->GetFragmentShaderModule(),
      .VertexBinding = meshVertex.GetBindingDescription(),
      .VertexAttributes = meshVertex.GetAttributeDescriptions(),
      .CullMode = cullMode,
      .DepthTest = materialDescription.PipelineState.DepthTest,
      .DepthWrite = materialDescription.PipelineState.DepthWrite,
      .DepthFormat = GBuffer::DepthFormat,
      .ColorFormats =
          {
              GBuffer::AlbedoMetallicFormat,
              GBuffer::NormalRoughnessFormat,
              GBuffer::EntityIDFormat,
          },
      .BlendAttachments =
          {
              materialBlendAttachment,
              materialBlendAttachment,
              entityIDBlendAttachment,
          },
      .DescriptorSetLayouts = {m_MaterialFrameDescriptorSetLayout,
                               m_MaterialDescriptorSetLayout},
      .PushConstantRanges = {pushConstantRange},
      .Topology = topology,
  };

  Scope<Pipeline> pipeline = MakeScope<Pipeline>();
  try {
    pipeline->Init(m_Context->Device, description);
  } catch (...) {
    pipeline->Destroy(m_Context->Device);
    throw;
  }

  Pipeline &result = *pipeline;
  m_GBufferPipelines.emplace(&materialTemplate, std::move(pipeline));
  return result;
}

void Renderer::PrepareTransparentPipelines(const RenderWorld &renderWorld) {
  for (const RenderObject &object : renderWorld.TransparentObjects) {
    const MaterialTemplate *materialTemplate = ResolveMaterialTemplate(object);
    if (!materialTemplate) {
      throw std::runtime_error("Transparent render object has no material");
    }

    GetOrCreateTransparentPipeline(*materialTemplate);
  }
}

Pipeline &Renderer::GetOrCreateTransparentPipeline(
    const MaterialTemplate &materialTemplate) {
  const auto existingPipeline = m_TransparentPipelines.find(&materialTemplate);
  if (existingPipeline != m_TransparentPipelines.end()) {
    return *existingPipeline->second;
  }

  if (!materialTemplate.IsValid()) {
    throw std::runtime_error(
        "Cannot create a transparent pipeline for an invalid material");
  }
  if (materialTemplate.GetRenderDomain() !=
      MaterialRenderDomain::ForwardTransparent) {
    throw std::runtime_error(
        "Transparent pipelines require a forward transparent material");
  }

  const MaterialTemplateDescription &materialDescription =
      materialTemplate.GetDescription();
  if (!materialDescription.CustomResources.empty()) {
    throw std::runtime_error(
        "Custom descriptor set 2 resources are not implemented yet");
  }

  auto *shader = m_ResourceManager->Load<Shader>(
      std::string(materialTemplate.GetShaderID()));
  if (!shader) {
    throw std::runtime_error("Failed to load transparent material shader: " +
                             std::string(materialTemplate.GetShaderID()));
  }

  VkCullModeFlags cullMode = VK_CULL_MODE_BACK_BIT;
  switch (materialDescription.PipelineState.CullMode) {
  case MaterialCullMode::None:
    cullMode = VK_CULL_MODE_NONE;
    break;
  case MaterialCullMode::Front:
    cullMode = VK_CULL_MODE_FRONT_BIT;
    break;
  case MaterialCullMode::Back:
    cullMode = VK_CULL_MODE_BACK_BIT;
    break;
  }

  VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  switch (materialDescription.PipelineState.Topology) {
  case MaterialPrimitiveTopology::TriangleList:
    topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    break;
  case MaterialPrimitiveTopology::TriangleStrip:
    topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    break;
  case MaterialPrimitiveTopology::LineList:
    topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    break;
  }

  VkPipelineColorBlendAttachmentState blendAttachment{
      .blendEnable = VK_TRUE,
      .colorBlendOp = VK_BLEND_OP_ADD,
      .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
      .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
      .alphaBlendOp = VK_BLEND_OP_ADD,
      .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
  };

  switch (materialDescription.PipelineState.BlendMode) {
  case MaterialBlendMode::Opaque:
    blendAttachment.blendEnable = VK_FALSE;
    blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
    break;
  case MaterialBlendMode::Alpha:
    blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    break;
  case MaterialBlendMode::PremultipliedAlpha:
    blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    break;
  case MaterialBlendMode::Additive:
    blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    break;
  }

  VkPipelineColorBlendAttachmentState entityIDAttachment{
      .blendEnable = VK_FALSE,
      .colorWriteMask = VK_COLOR_COMPONENT_R_BIT,
  };

  VkPushConstantRange pushConstantRange{
      .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
      .offset = 0,
      .size = sizeof(MaterialObjectPushConstants),
  };

  const auto meshVertex = MeshVertex::GetLayout();
  PipelineDescription description{
      .VertexShader = shader->GetVertexShaderModule(),
      .FragmentShader = shader->GetFragmentShaderModule(),
      .VertexBinding = meshVertex.GetBindingDescription(),
      .VertexAttributes = meshVertex.GetAttributeDescriptions(),
      .CullMode = cullMode,
      .DepthTest = materialDescription.PipelineState.DepthTest,
      .DepthWrite = materialDescription.PipelineState.DepthWrite,
      .DepthFormat = GBuffer::DepthFormat,
      .ColorFormats = {HDRSceneColor::Format, GBuffer::EntityIDFormat},
      .BlendAttachments = {blendAttachment, entityIDAttachment},
      .DescriptorSetLayouts = {m_MaterialFrameDescriptorSetLayout,
                               m_MaterialDescriptorSetLayout,
                               m_TransparentSceneDescriptorSetLayout},
      .PushConstantRanges = {pushConstantRange},
      .Topology = topology,
  };

  Scope<Pipeline> pipeline = MakeScope<Pipeline>();
  try {
    pipeline->Init(m_Context->Device, description);
  } catch (...) {
    pipeline->Destroy(m_Context->Device);
    throw;
  }

  Pipeline &result = *pipeline;
  m_TransparentPipelines.emplace(&materialTemplate, std::move(pipeline));
  return result;
}

void Renderer::CreateGBufferDescriptorResources() {
  VkSamplerCreateInfo samplerInfo{
      .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
      .magFilter = VK_FILTER_NEAREST,
      .minFilter = VK_FILTER_NEAREST,
      .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
  };

  if (vkCreateSampler(m_Context->Device, &samplerInfo, nullptr,
                      &m_GBufferSampler) != VK_SUCCESS) {
    throw std::runtime_error("Failed To Create GBuffer Debug Sampler");
  }

  std::array<VkDescriptorSetLayoutBinding, 16> bindings{};
  for (uint32_t i = 0; i < 4; ++i) {
    bindings[i] = {
        .binding = i,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .descriptorCount = 1,
        .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
    };
  }
  bindings[4] = {
      .binding = 4,
      .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[5] = {
      .binding = 5,
      .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[6] = {
      .binding = 6,
      .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[7] = {
      .binding = 7,
      .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[8] = {
      .binding = 8,
      .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[9] = {
      .binding = 9,
      .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[10] = {
      .binding = 10,
      .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[11] = {
      .binding = 11,
      .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[12] = {
      .binding = 12,
      .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[13] = {
      .binding = 13,
      .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[14] = {
      .binding = 14,
      .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[15] = {
      .binding = 15,
      .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };

  VkDescriptorSetLayoutCreateInfo layoutInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
      .bindingCount = static_cast<uint32_t>(bindings.size()),
      .pBindings = bindings.data(),
  };

  if (vkCreateDescriptorSetLayout(m_Context->Device, &layoutInfo, nullptr,
                                  &m_GBufferDescriptorSetLayout) !=
      VK_SUCCESS) {
    throw std::runtime_error(
        "Failed To Create GBuffer Debug Descriptor Set Layout");
  }

  std::array<VkDescriptorPoolSize, 3> poolSizes{
      VkDescriptorPoolSize{
          .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
          .descriptorCount = MAX_FRAMES_IN_FLIGHT * 7,
      },
      VkDescriptorPoolSize{
          .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
          .descriptorCount = MAX_FRAMES_IN_FLIGHT * 6,
      },
      VkDescriptorPoolSize{
          .type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
          .descriptorCount = MAX_FRAMES_IN_FLIGHT * 3,
      },
  };
  VkDescriptorPoolCreateInfo poolInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
      .maxSets = MAX_FRAMES_IN_FLIGHT,
      .poolSizeCount = static_cast<uint32_t>(poolSizes.size()),
      .pPoolSizes = poolSizes.data(),
  };

  if (vkCreateDescriptorPool(m_Context->Device, &poolInfo, nullptr,
                             &m_GBufferDescriptorPool) != VK_SUCCESS) {
    throw std::runtime_error("Failed To Create GBuffer Debug Descriptor Pool");
  }

  std::array<VkDescriptorSetLayout, MAX_FRAMES_IN_FLIGHT> layouts;
  layouts.fill(m_GBufferDescriptorSetLayout);

  VkDescriptorSetAllocateInfo allocInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
      .descriptorPool = m_GBufferDescriptorPool,
      .descriptorSetCount = MAX_FRAMES_IN_FLIGHT,
      .pSetLayouts = layouts.data(),
  };

  if (vkAllocateDescriptorSets(m_Context->Device, &allocInfo,
                               m_GBufferDescriptorSets.data()) != VK_SUCCESS) {
    throw std::runtime_error(
        "Failed To Allocate GBuffer Debug Descriptor Sets");
  }

  UpdateGBufferDescriptorSets();
}

void Renderer::CreateTransparentSceneDescriptorResources() {
  std::array<VkDescriptorSetLayoutBinding, 12> bindings{};
  for (uint32_t bindingIndex = 0; bindingIndex < 6; ++bindingIndex) {
    bindings[bindingIndex] = {
        .binding = bindingIndex,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .descriptorCount = 1,
        .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
    };
  }
  bindings[6] = {
      .binding = 6,
      .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[7] = {
      .binding = 7,
      .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[8] = {
      .binding = MaterialShaderContract::SceneSpotShadowDataBinding,
      .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[9] = {
      .binding = MaterialShaderContract::SceneSpotShadowMapBinding,
      .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[10] = {
      .binding = MaterialShaderContract::ScenePointShadowDataBinding,
      .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  bindings[11] = {
      .binding = MaterialShaderContract::ScenePointShadowMapBinding,
      .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };

  VkDescriptorSetLayoutCreateInfo layoutInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
      .bindingCount = static_cast<uint32_t>(bindings.size()),
      .pBindings = bindings.data(),
  };
  if (vkCreateDescriptorSetLayout(m_Context->Device, &layoutInfo, nullptr,
                                  &m_TransparentSceneDescriptorSetLayout) !=
      VK_SUCCESS) {
    throw std::runtime_error(
        "Failed to create transparent scene descriptor set layout");
  }

  std::array<VkDescriptorPoolSize, 3> poolSizes{
      VkDescriptorPoolSize{
          .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
          .descriptorCount = MAX_FRAMES_IN_FLIGHT * 6,
      },
      VkDescriptorPoolSize{
          .type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
          .descriptorCount = MAX_FRAMES_IN_FLIGHT * 3,
      },
      VkDescriptorPoolSize{
          .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
          .descriptorCount = MAX_FRAMES_IN_FLIGHT * 3,
      },
  };
  VkDescriptorPoolCreateInfo poolInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
      .maxSets = MAX_FRAMES_IN_FLIGHT,
      .poolSizeCount = static_cast<uint32_t>(poolSizes.size()),
      .pPoolSizes = poolSizes.data(),
  };
  if (vkCreateDescriptorPool(m_Context->Device, &poolInfo, nullptr,
                             &m_TransparentSceneDescriptorPool) != VK_SUCCESS) {
    throw std::runtime_error(
        "Failed to create transparent scene descriptor pool");
  }

  std::array<VkDescriptorSetLayout, MAX_FRAMES_IN_FLIGHT> layouts;
  layouts.fill(m_TransparentSceneDescriptorSetLayout);
  VkDescriptorSetAllocateInfo allocateInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
      .descriptorPool = m_TransparentSceneDescriptorPool,
      .descriptorSetCount = MAX_FRAMES_IN_FLIGHT,
      .pSetLayouts = layouts.data(),
  };
  if (vkAllocateDescriptorSets(m_Context->Device, &allocateInfo,
                               m_TransparentSceneDescriptorSets.data()) !=
      VK_SUCCESS) {
    throw std::runtime_error(
        "Failed to allocate transparent scene descriptor sets");
  }

  UpdateTransparentSceneDescriptorSets();
}

void Renderer::CreateGBufferDebugPipeline() {
  auto *shader = m_ResourceManager->Load<Shader>("gbuffer_debug");

  VkPipelineColorBlendAttachmentState blendAttachment{
      .blendEnable = VK_FALSE,
      .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
  };

  VkPushConstantRange pushConstantRange{
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
      .offset = 0,
      .size = sizeof(GBufferDebugPushConstants),
  };

  PipelineDescription description{
      .VertexShader = shader->GetVertexShaderModule(),
      .FragmentShader = shader->GetFragmentShaderModule(),
      .CullMode = VK_CULL_MODE_NONE,
      .DepthTest = VK_FALSE,
      .DepthWrite = VK_FALSE,
      .ColorFormats = {m_Context->Swapchain.Format},
      .BlendAttachments = {blendAttachment},
      .DescriptorSetLayouts = {m_GBufferDescriptorSetLayout},
      .PushConstantRanges = {pushConstantRange},
  };

  m_GBufferDebugPipeline.Init(m_Context->Device, description);
}

void Renderer::CreateDeferredLightingPipeline() {
  auto *shader = m_ResourceManager->Load<Shader>("lighting");

  VkPipelineColorBlendAttachmentState blendAttachment{
      .blendEnable = VK_FALSE,
      .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
  };

  VkPushConstantRange pushConstantRange{
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
      .offset = 0,
      .size = sizeof(DeferredLightingPushConstants),
  };

  PipelineDescription description{
      .VertexShader = shader->GetVertexShaderModule(),
      .FragmentShader = shader->GetFragmentShaderModule(),
      .CullMode = VK_CULL_MODE_NONE,
      .DepthTest = VK_FALSE,
      .DepthWrite = VK_FALSE,
      .ColorFormats = {HDRSceneColor::Format},
      .BlendAttachments = {blendAttachment},
      .DescriptorSetLayouts = {m_GBufferDescriptorSetLayout},
      .PushConstantRanges = {pushConstantRange},
  };

  m_DeferredLightingPipeline.Init(m_Context->Device, description);
}

void Renderer::CreateTiledLightCullingPipeline() {
  auto *shader = m_ResourceManager->Load<ComputeShader>("light_cull");

  VkPushConstantRange pushConstantRange{
      .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
      .offset = 0,
      .size = sizeof(TiledLightCullingPushConstants),
  };

  m_TiledLightCullingPipeline.Init(
      m_Context->Device, shader->GetComputeModule(),
      {m_GBufferDescriptorSetLayout}, {pushConstantRange});
}

void Renderer::CreateToneMappingDescriptorResources() {
  VkSamplerCreateInfo samplerInfo{
      .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
      .magFilter = VK_FILTER_LINEAR,
      .minFilter = VK_FILTER_LINEAR,
      .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
  };

  if (vkCreateSampler(m_Context->Device, &samplerInfo, nullptr,
                      &m_ToneMappingSampler) != VK_SUCCESS) {
    throw std::runtime_error("Failed To Create Tone Mapping Sampler");
  }

  VkDescriptorSetLayoutBinding binding{
      .binding = 0,
      .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };

  VkDescriptorSetLayoutCreateInfo layoutInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
      .bindingCount = 1,
      .pBindings = &binding,
  };

  if (vkCreateDescriptorSetLayout(m_Context->Device, &layoutInfo, nullptr,
                                  &m_ToneMappingDescriptorSetLayout) !=
      VK_SUCCESS) {
    throw std::runtime_error(
        "Failed To Create Tone Mapping Descriptor Set Layout");
  }

  VkDescriptorPoolSize poolSize{
      .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = MAX_FRAMES_IN_FLIGHT,
  };
  VkDescriptorPoolCreateInfo poolInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
      .maxSets = MAX_FRAMES_IN_FLIGHT,
      .poolSizeCount = 1,
      .pPoolSizes = &poolSize,
  };

  if (vkCreateDescriptorPool(m_Context->Device, &poolInfo, nullptr,
                             &m_ToneMappingDescriptorPool) != VK_SUCCESS) {
    throw std::runtime_error("Failed To Create Tone Mapping Descriptor Pool");
  }

  std::array<VkDescriptorSetLayout, MAX_FRAMES_IN_FLIGHT> layouts;
  layouts.fill(m_ToneMappingDescriptorSetLayout);

  VkDescriptorSetAllocateInfo allocInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
      .descriptorPool = m_ToneMappingDescriptorPool,
      .descriptorSetCount = MAX_FRAMES_IN_FLIGHT,
      .pSetLayouts = layouts.data(),
  };

  if (vkAllocateDescriptorSets(m_Context->Device, &allocInfo,
                               m_ToneMappingDescriptorSets.data()) !=
      VK_SUCCESS) {
    throw std::runtime_error("Failed To Allocate Tone Mapping Descriptor Sets");
  }

  UpdateToneMappingDescriptorSets();
}

void Renderer::CreateToneMappingPipeline() {
  auto *shader = m_ResourceManager->Load<Shader>("tonemap");

  VkPipelineColorBlendAttachmentState blendAttachment{
      .blendEnable = VK_FALSE,
      .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
  };

  VkPushConstantRange pushConstantRange{
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
      .offset = 0,
      .size = sizeof(ToneMappingPushConstants),
  };

  PipelineDescription description{
      .VertexShader = shader->GetVertexShaderModule(),
      .FragmentShader = shader->GetFragmentShaderModule(),
      .CullMode = VK_CULL_MODE_NONE,
      .DepthTest = VK_FALSE,
      .DepthWrite = VK_FALSE,
      .ColorFormats = {m_Context->Swapchain.Format},
      .BlendAttachments = {blendAttachment},
      .DescriptorSetLayouts = {m_ToneMappingDescriptorSetLayout},
      .PushConstantRanges = {pushConstantRange},
  };

  m_ToneMappingPipeline.Init(m_Context->Device, description);
}

void Renderer::CreateGridPipeline() {
  auto *shader = m_ResourceManager->Load<Shader>("grid");

  // Color Blending
  VkPipelineColorBlendAttachmentState colorBlendAttachment{
      .blendEnable = VK_TRUE,
      .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
      .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
      .colorBlendOp = VK_BLEND_OP_ADD,
      .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
      .dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO,
      .alphaBlendOp = VK_BLEND_OP_ADD,
      .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
  };

  // Pipeline Layout
  VkPushConstantRange pushConstantRange{
      .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
      .offset = 0,
      .size = sizeof(GridPushConstants),
  };

  PipelineDescription description{
      .VertexShader = shader->GetVertexShaderModule(),
      .FragmentShader = shader->GetFragmentShaderModule(),
      .CullMode = VK_CULL_MODE_NONE,
      .DepthTest = VK_TRUE,
      .DepthWrite = VK_FALSE,
      .DepthFormat = GBuffer::DepthFormat,
      .ColorFormats = {m_Context->Swapchain.Format},
      .BlendAttachments = {colorBlendAttachment},
      .PushConstantRanges = {pushConstantRange},
  };

  m_GridPipeline.Init(m_Context->Device, description);
}

void Renderer::CreateOutlinePipeline() {
  auto *shader = m_ResourceManager->Load<Shader>("editor_outline");

  // TODO: I'm not sure the outline needs blending
  VkPipelineColorBlendAttachmentState blendAttachment{
      .blendEnable = VK_TRUE,
      .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
      .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
      .colorBlendOp = VK_BLEND_OP_ADD,
      .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
      .dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO,
      .alphaBlendOp = VK_BLEND_OP_ADD,
      .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
  };

  VkPushConstantRange pushConstantRange{
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
      .offset = 0,
      .size = sizeof(OutlinePushConstants),
  };

  PipelineDescription description{
      .VertexShader = shader->GetVertexShaderModule(),
      .FragmentShader = shader->GetFragmentShaderModule(),
      .CullMode = VK_CULL_MODE_NONE,
      .DepthTest = VK_FALSE,
      .DepthWrite = VK_FALSE,
      .ColorFormats = {m_Context->Swapchain.Format},
      .BlendAttachments = {blendAttachment},
      .DescriptorSetLayouts = {m_OutlineDescriptorSetLayout},
      .PushConstantRanges = {pushConstantRange},
  };

  m_OutlinePipeline.Init(m_Context->Device, description);
}

void Renderer::CreateDirectionalShadowPipeline() {
  auto *shader = m_ResourceManager->Load<Shader>("directional_shadow");
  const auto meshVertex = MeshVertex::GetLayout();

  VkPushConstantRange pushConstantRange{
      .stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
      .offset = 0,
      .size = sizeof(DirectionalShadowPushConstants),
  };

  PipelineDescription description{
      .VertexShader = shader->GetVertexShaderModule(),
      .FragmentShader = shader->GetFragmentShaderModule(),
      .VertexBinding = meshVertex.GetBindingDescription(),
      .VertexAttributes = meshVertex.GetAttributeDescriptions(),
      .CullMode = VK_CULL_MODE_BACK_BIT,
      .DepthTest = VK_TRUE,
      .DepthWrite = VK_TRUE,
      .DepthFormat = GBuffer::DepthFormat,
      .DepthBias = VK_TRUE,
      .DepthBiasConstant = 1.25f,
      .DepthBiasSlope = 1.75f,
      .PushConstantRanges = {pushConstantRange},
      .Topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
  };

  m_DirectionalShadowPipeline.Init(m_Context->Device, description);
}

void Renderer::CreateSelectionMaskPipeline() {
  auto *shader = m_ResourceManager->Load<Shader>("selection_mask");
  const auto meshVertex = MeshVertex::GetLayout();

  VkPipelineColorBlendAttachmentState maskAttachment{
      .blendEnable = VK_FALSE,
      .colorWriteMask = VK_COLOR_COMPONENT_R_BIT,
  };

  VkPushConstantRange pushConstantRange{
      .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
      .offset = 0,
      .size = sizeof(MaterialObjectPushConstants),
  };

  PipelineDescription description{
      .VertexShader = shader->GetVertexShaderModule(),
      .FragmentShader = shader->GetFragmentShaderModule(),
      .VertexBinding = meshVertex.GetBindingDescription(),
      .VertexAttributes = meshVertex.GetAttributeDescriptions(),
      .CullMode = VK_CULL_MODE_NONE,
      .DepthTest = VK_FALSE,
      .DepthWrite = VK_FALSE,
      .ColorFormats = {GBuffer::EntityIDFormat},
      .BlendAttachments = {maskAttachment},
      .DescriptorSetLayouts = {m_MaterialFrameDescriptorSetLayout},
      .PushConstantRanges = {pushConstantRange},
      .Topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
  };

  m_SelectionMaskPipeline.Init(m_Context->Device, description);
}

void Renderer::CreateOutlineDescriptorResources() {
  VkSamplerCreateInfo samplerInfo{
      .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
      .magFilter = VK_FILTER_NEAREST,
      .minFilter = VK_FILTER_NEAREST,
      .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
  };
  if (vkCreateSampler(m_Context->Device, &samplerInfo, nullptr,
                      &m_OutlineSampler) != VK_SUCCESS) {
    throw std::runtime_error("Failed To Create Outline Sampler");
  }

  VkDescriptorSetLayoutBinding entityIDBufferBinding{
      .binding = 0,
      .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };

  VkDescriptorSetLayoutCreateInfo layoutInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
      .bindingCount = 1,
      .pBindings = &entityIDBufferBinding,
  };

  if (vkCreateDescriptorSetLayout(m_Context->Device, &layoutInfo, nullptr,
                                  &m_OutlineDescriptorSetLayout) !=
      VK_SUCCESS) {
    throw std::runtime_error("Failed to Create Outline Descriptor Set Layout");
  }

  VkDescriptorPoolSize poolSize{
      .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = MAX_FRAMES_IN_FLIGHT,
  };
  VkDescriptorPoolCreateInfo poolInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
      .maxSets = MAX_FRAMES_IN_FLIGHT,
      .poolSizeCount = 1,
      .pPoolSizes = &poolSize,
  };

  if (vkCreateDescriptorPool(m_Context->Device, &poolInfo, nullptr,
                             &m_OutlineDescriptorPool) != VK_SUCCESS) {
    throw std::runtime_error("Failed To Create Outline Descriptor Pool");
  }

  std::array<VkDescriptorSetLayout, MAX_FRAMES_IN_FLIGHT> layouts;
  layouts.fill(m_OutlineDescriptorSetLayout);

  VkDescriptorSetAllocateInfo allocInfo{
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
      .descriptorPool = m_OutlineDescriptorPool,
      .descriptorSetCount = MAX_FRAMES_IN_FLIGHT,
      .pSetLayouts = layouts.data(),
  };

  if (vkAllocateDescriptorSets(m_Context->Device, &allocInfo,
                               m_OutlineDescriptorSets.data()) != VK_SUCCESS) {
    throw std::runtime_error("Failed To Allocate Outline DescriptorSets");
  }

  UpdateOutlineDescriptorSets();
}

void Renderer::CreateDebugLinePipeline() {
  auto *shader = m_ResourceManager->Load<Shader>("gizmo");

  auto vertex = DebugLineVertex::GetLayout();

  VkPipelineColorBlendAttachmentState blendAttachment{
      .blendEnable = VK_FALSE,
      .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
  };

  VkPushConstantRange pushConstantRange{
      .stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
      .offset = 0,
      .size = sizeof(DebugLinePushConstants),
  };

  PipelineDescription description{
      .VertexShader = shader->GetVertexShaderModule(),
      .FragmentShader = shader->GetFragmentShaderModule(),
      .VertexBinding = vertex.GetBindingDescription(),
      .VertexAttributes = vertex.GetAttributeDescriptions(),
      .PolygonMode = VK_POLYGON_MODE_LINE,
      .CullMode = VK_CULL_MODE_NONE,
      .LineWidth = 2.0f,
      .DepthTest = VK_FALSE,
      .DepthWrite = VK_FALSE,
      .ColorFormats = {m_Context->Swapchain.Format},
      .BlendAttachments = {blendAttachment},
      .PushConstantRanges = {pushConstantRange},
      .Topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
  };

  m_DebugLinePipeline.Init(m_Context->Device, description);
}

void Renderer::AllocateCommandBuffer() {
  VkCommandBufferAllocateInfo allocInfo{
      .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
      .commandPool = m_Context->GraphicsCommandPool,
      .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
      .commandBufferCount = 1,
  };

  for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
    if (vkAllocateCommandBuffers(m_Context->Device, &allocInfo,
                                 &m_Frames[i].CommandBuffer) != VK_SUCCESS) {
      throw std::runtime_error("Failed To Allocate Command Buffers");
    }
  }
}

void Renderer::CreateSyncObjects() {
  VkSemaphoreCreateInfo semaphoreInfo{
      .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
  };
  for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
    if (vkCreateSemaphore(m_Context->Device, &semaphoreInfo, nullptr,
                          &m_Frames[i].PresentCompleteSemaphore) !=
        VK_SUCCESS) {
      throw std::runtime_error("Failed To Create Present Complete Semaphore");
    }
    VkFenceCreateInfo fenceInfo{
        .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
        .flags = VK_FENCE_CREATE_SIGNALED_BIT,
    };
    if (vkCreateFence(m_Context->Device, &fenceInfo, nullptr,
                      &m_Frames[i].DrawFence) != VK_SUCCESS) {
      throw std::runtime_error("Failed To Create Draw Fence");
    }
  }

  size_t swapchanSize = m_Context->Swapchain.Images.size();
  m_RenderFinishedSemaphores.resize(swapchanSize);
  for (size_t i = 0; i < swapchanSize; ++i) {
    if (vkCreateSemaphore(m_Context->Device, &semaphoreInfo, nullptr,
                          &m_RenderFinishedSemaphores[i]) != VK_SUCCESS) {
      throw std::runtime_error("Failed To Create Render Finished Semaphore");
    }
  }
}

void Renderer::TransitionImageLayout(VkCommandBuffer cmd, VkImage image,
                                     VkImageAspectFlags aspect,
                                     VkImageLayout oldLayout,
                                     VkImageLayout newLayout,
                                     VkAccessFlags2 srcAccessMask,
                                     VkAccessFlags2 dstAccessMask,
                                     VkPipelineStageFlags2 srcStageMask,
                                     VkPipelineStageFlags2 dstStageMask,
                                     uint32_t layerCount) const {
  VkImageMemoryBarrier2 barrier{
      .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
      .srcStageMask = srcStageMask,
      .srcAccessMask = srcAccessMask,
      .dstStageMask = dstStageMask,
      .dstAccessMask = dstAccessMask,
      .oldLayout = oldLayout,
      .newLayout = newLayout,
      .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .image = image,
      .subresourceRange{
          .aspectMask = aspect,
          .baseMipLevel = 0,
          .levelCount = 1,
          .baseArrayLayer = 0,
          .layerCount = layerCount,
      },
  };
  VkDependencyInfo dependencyInfo{
      .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
      .dependencyFlags = 0,
      .imageMemoryBarrierCount = 1,
      .pImageMemoryBarriers = &barrier,
  };

  vkCmdPipelineBarrier2(cmd, &dependencyInfo);
}

FrameData &Renderer::BeginFrame() {
  VkCommandBufferBeginInfo beginInfo{
      .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
      .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
  };

  FrameData &frameData = m_Frames[m_FrameIndex];

  if (vkBeginCommandBuffer(frameData.CommandBuffer, &beginInfo) != VK_SUCCESS) {
    throw std::runtime_error("Failed To start Forward Pass Command Buffer");
  }

  return frameData;
}

void Renderer::EndFrame(FrameData &frame) {
  TransitionImageLayout(
      frame.CommandBuffer, m_Context->Swapchain.Images[m_ImageIndex],
      VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
      {}, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT);

  vkEndCommandBuffer(frame.CommandBuffer);
}

void Renderer::RecordDirectionalShadowPass(FrameData &frame,
                                           const RenderWorld &renderWorld) {
  ZoneScopedN("Record Directional Shadow Pass");

  if (m_DirectionalShadowData.Settings.x < 0.5f) {
    TransitionImageLayout(
        frame.CommandBuffer, frame.DirectionalShadowMap.GetImage(),
        VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, {},
        VK_ACCESS_2_SHADER_READ_BIT, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
    return;
  }

  TransitionImageLayout(frame.CommandBuffer,
                        frame.DirectionalShadowMap.GetImage(),
                        VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, {},
                        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                            VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT);

  VkClearValue clearDepth{
      .depthStencil = {1.0f, 0},
  };
  VkRenderingAttachmentInfo depthAttachment{
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = frame.DirectionalShadowMap.GetView(),
      .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .clearValue = clearDepth,
  };
  VkRenderingInfo renderingInfo{
      .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
      .renderArea = {.offset = {0, 0},
                     .extent = {DIRECTIONAL_SHADOW_RESOLUTION,
                                DIRECTIONAL_SHADOW_RESOLUTION}},
      .layerCount = 1,
      .pDepthAttachment = &depthAttachment,
  };

  vkCmdBeginRendering(frame.CommandBuffer, &renderingInfo);

  VkViewport viewport{
      .x = 0.0f,
      .y = 0.0f,
      .width = static_cast<float>(DIRECTIONAL_SHADOW_RESOLUTION),
      .height = static_cast<float>(DIRECTIONAL_SHADOW_RESOLUTION),
      .minDepth = 0.0f,
      .maxDepth = 1.0f,
  };
  vkCmdSetViewport(frame.CommandBuffer, 0, 1, &viewport);

  VkRect2D scissor{
      .offset = {0, 0},
      .extent = {DIRECTIONAL_SHADOW_RESOLUTION, DIRECTIONAL_SHADOW_RESOLUTION},
  };
  vkCmdSetScissor(frame.CommandBuffer, 0, 1, &scissor);
  vkCmdBindPipeline(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    m_DirectionalShadowPipeline.Handle);

  for (const RenderObject &object : renderWorld.OpaqueObjects) {
    if (!object.MeshResource)
      continue;

    DirectionalShadowPushConstants push{
        .ViewProjection = m_DirectionalShadowData.ViewProjection,
        .Model = object.Transform,
    };
    vkCmdPushConstants(frame.CommandBuffer, m_DirectionalShadowPipeline.Layout,
                       VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(push), &push);

    VkBuffer vertexBuffer = object.MeshResource->GetVertexBuffer()->Get();
    constexpr VkDeviceSize vertexOffset = 0;
    vkCmdBindVertexBuffers(frame.CommandBuffer, 0, 1, &vertexBuffer,
                           &vertexOffset);
    vkCmdBindIndexBuffer(frame.CommandBuffer,
                         object.MeshResource->GetIndexBuffer()->Get(), 0,
                         object.MeshResource->GetIndexBuffer()->GetIndexType());
    vkCmdDrawIndexed(frame.CommandBuffer, object.MeshResource->GetIndexCount(),
                     1, 0, 0, 0);
  }

  vkCmdEndRendering(frame.CommandBuffer);

  TransitionImageLayout(frame.CommandBuffer,
                        frame.DirectionalShadowMap.GetImage(),
                        VK_IMAGE_ASPECT_DEPTH_BIT,
                        VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                        VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
                        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                        VK_ACCESS_2_SHADER_READ_BIT,
                        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                            VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
}

void Renderer::RecordSpotShadowPass(FrameData &frame,
                                    const RenderWorld &renderWorld) {
  ZoneScopedN("Record Spot Shadow Pass");

  const uint32_t shadowCount = static_cast<uint32_t>(
      glm::clamp(m_SpotShadowData.Settings.x, 0.0f,
                 static_cast<float>(MAX_SPOT_SHADOWS)));
  if (shadowCount == 0) {
    TransitionImageLayout(
        frame.CommandBuffer, frame.SpotShadowMaps.GetImage(),
        VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, {},
        VK_ACCESS_2_SHADER_READ_BIT, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, MAX_SPOT_SHADOWS);
    return;
  }

  TransitionImageLayout(
      frame.CommandBuffer, frame.SpotShadowMaps.GetImage(),
      VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
      VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, {},
      VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
      VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
      VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
          VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
      MAX_SPOT_SHADOWS);

  const VkViewport viewport{
      .x = 0.0f,
      .y = 0.0f,
      .width = static_cast<float>(SPOT_SHADOW_RESOLUTION),
      .height = static_cast<float>(SPOT_SHADOW_RESOLUTION),
      .minDepth = 0.0f,
      .maxDepth = 1.0f,
  };
  const VkRect2D scissor{
      .offset = {0, 0},
      .extent = {SPOT_SHADOW_RESOLUTION, SPOT_SHADOW_RESOLUTION},
  };
  const VkClearValue clearDepth{
      .depthStencil = {1.0f, 0},
  };

  vkCmdSetViewport(frame.CommandBuffer, 0, 1, &viewport);
  vkCmdSetScissor(frame.CommandBuffer, 0, 1, &scissor);
  vkCmdBindPipeline(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    m_DirectionalShadowPipeline.Handle);

  for (uint32_t shadowSlot = 0; shadowSlot < shadowCount; ++shadowSlot) {
    const VkRenderingAttachmentInfo depthAttachment{
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = frame.SpotShadowMaps.GetLayerView(shadowSlot),
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue = clearDepth,
    };
    const VkRenderingInfo renderingInfo{
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = {.offset = {0, 0},
                       .extent = {SPOT_SHADOW_RESOLUTION,
                                  SPOT_SHADOW_RESOLUTION}},
        .layerCount = 1,
        .pDepthAttachment = &depthAttachment,
    };

    vkCmdBeginRendering(frame.CommandBuffer, &renderingInfo);
    for (const RenderObject &object : renderWorld.OpaqueObjects) {
      if (!object.MeshResource)
        continue;

      const DirectionalShadowPushConstants push{
          .ViewProjection =
              m_SpotShadowData.ViewProjections[shadowSlot],
          .Model = object.Transform,
      };
      vkCmdPushConstants(frame.CommandBuffer,
                         m_DirectionalShadowPipeline.Layout,
                         VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(push), &push);

      VkBuffer vertexBuffer = object.MeshResource->GetVertexBuffer()->Get();
      constexpr VkDeviceSize vertexOffset = 0;
      vkCmdBindVertexBuffers(frame.CommandBuffer, 0, 1, &vertexBuffer,
                             &vertexOffset);
      vkCmdBindIndexBuffer(
          frame.CommandBuffer,
          object.MeshResource->GetIndexBuffer()->Get(), 0,
          object.MeshResource->GetIndexBuffer()->GetIndexType());
      vkCmdDrawIndexed(frame.CommandBuffer,
                       object.MeshResource->GetIndexCount(), 1, 0, 0, 0);
    }
    vkCmdEndRendering(frame.CommandBuffer);
  }

  TransitionImageLayout(
      frame.CommandBuffer, frame.SpotShadowMaps.GetImage(),
      VK_IMAGE_ASPECT_DEPTH_BIT,
      VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
      VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
      VK_ACCESS_2_SHADER_READ_BIT,
      VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
          VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, MAX_SPOT_SHADOWS);
}

void Renderer::RecordPointShadowPass(FrameData &frame,
                                     const RenderWorld &renderWorld) {
  ZoneScopedN("Record Point Shadow Pass");

  const uint32_t shadowCount = static_cast<uint32_t>(
      glm::clamp(m_PointShadowData.Settings.x, 0.0f,
                 static_cast<float>(MAX_POINT_SHADOWS)));
  if (shadowCount == 0) {
    TransitionImageLayout(
        frame.CommandBuffer, frame.PointShadowMaps.GetImage(),
        VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, {},
        VK_ACCESS_2_SHADER_READ_BIT, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, MAX_POINT_SHADOWS * 6);
    return;
  }

  TransitionImageLayout(
      frame.CommandBuffer, frame.PointShadowMaps.GetImage(),
      VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
      VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, {},
      VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
      VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
      VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
          VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
      MAX_POINT_SHADOWS * 6);

  const VkViewport viewport{
      .x = 0.0f,
      .y = 0.0f,
      .width = static_cast<float>(POINT_SHADOW_RESOLUTION),
      .height = static_cast<float>(POINT_SHADOW_RESOLUTION),
      .minDepth = 0.0f,
      .maxDepth = 1.0f,
  };
  const VkRect2D scissor{
      .offset = {0, 0},
      .extent = {POINT_SHADOW_RESOLUTION, POINT_SHADOW_RESOLUTION},
  };
  const VkClearValue clearDepth{
      .depthStencil = {1.0f, 0},
  };

  vkCmdSetViewport(frame.CommandBuffer, 0, 1, &viewport);
  vkCmdSetScissor(frame.CommandBuffer, 0, 1, &scissor);
  vkCmdBindPipeline(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    m_DirectionalShadowPipeline.Handle);

  for (uint32_t shadowSlot = 0; shadowSlot < shadowCount; ++shadowSlot) {
    for (uint32_t face = 0; face < 6; ++face) {
      const uint32_t layer = shadowSlot * 6 + face;
      const VkRenderingAttachmentInfo depthAttachment{
          .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
          .imageView = frame.PointShadowMaps.GetLayerView(layer),
          .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
          .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
          .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
          .clearValue = clearDepth,
      };
      const VkRenderingInfo renderingInfo{
          .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
          .renderArea = {.offset = {0, 0},
                         .extent = {POINT_SHADOW_RESOLUTION,
                                    POINT_SHADOW_RESOLUTION}},
          .layerCount = 1,
          .pDepthAttachment = &depthAttachment,
      };

      vkCmdBeginRendering(frame.CommandBuffer, &renderingInfo);
      for (const RenderObject &object : renderWorld.OpaqueObjects) {
        if (!object.MeshResource)
          continue;

        const DirectionalShadowPushConstants push{
            .ViewProjection =
                m_PointShadowViewProjections[shadowSlot][face],
            .Model = object.Transform,
        };
        vkCmdPushConstants(frame.CommandBuffer,
                           m_DirectionalShadowPipeline.Layout,
                           VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(push), &push);

        VkBuffer vertexBuffer = object.MeshResource->GetVertexBuffer()->Get();
        constexpr VkDeviceSize vertexOffset = 0;
        vkCmdBindVertexBuffers(frame.CommandBuffer, 0, 1, &vertexBuffer,
                               &vertexOffset);
        vkCmdBindIndexBuffer(
            frame.CommandBuffer,
            object.MeshResource->GetIndexBuffer()->Get(), 0,
            object.MeshResource->GetIndexBuffer()->GetIndexType());
        vkCmdDrawIndexed(frame.CommandBuffer,
                         object.MeshResource->GetIndexCount(), 1, 0, 0, 0);
      }
      vkCmdEndRendering(frame.CommandBuffer);
    }
  }

  TransitionImageLayout(
      frame.CommandBuffer, frame.PointShadowMaps.GetImage(),
      VK_IMAGE_ASPECT_DEPTH_BIT,
      VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
      VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
      VK_ACCESS_2_SHADER_READ_BIT,
      VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
          VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, MAX_POINT_SHADOWS * 6);
}

void Renderer::RecordGBufferPass(FrameData &frame,
                                 const RenderWorld &renderWorld) {
  ZoneScopedN("Record GBuffer Pass");

  GBuffer &gbuffer = frame.GeometryBuffer;

  TransitionImageLayout(frame.CommandBuffer, gbuffer.AlbedoMetallic.GetImage(),
                        VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, {},
                        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);

  TransitionImageLayout(frame.CommandBuffer, gbuffer.NormalRoughness.GetImage(),
                        VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, {},
                        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);

  TransitionImageLayout(frame.CommandBuffer, gbuffer.EntityID.GetImage(),
                        VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, {},
                        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);

  TransitionImageLayout(frame.CommandBuffer, gbuffer.Depth.GetImage(),
                        VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, {},
                        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT);

  VkClearValue clearAlbedoMetallic{
      .color = {{0.0f, 0.0f, 0.0f, 0.0f}},
  };
  VkClearValue clearNormalRoughness{
      .color = {{0.0f, 0.0f, 1.0f, 1.0f}},
  };
  VkClearValue clearEntityID{
      .color = {.uint32 = {Entity::NULL_ENTITY, 0, 0, 0}},
  };

  std::array<VkRenderingAttachmentInfo, 3> colorAttachments{};
  colorAttachments[0] = {
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = gbuffer.AlbedoMetallic.GetView(),
      .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .clearValue = clearAlbedoMetallic,
  };
  colorAttachments[1] = {
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = gbuffer.NormalRoughness.GetView(),
      .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .clearValue = clearNormalRoughness,
  };
  colorAttachments[2] = {
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = gbuffer.EntityID.GetView(),
      .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .clearValue = clearEntityID,
  };

  VkClearValue clearDepth{
      .depthStencil = {1.0f, 0},
  };
  VkRenderingAttachmentInfo depthAttachment{
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = gbuffer.Depth.GetView(),
      .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .clearValue = clearDepth,
  };

  VkRenderingInfo renderingInfo{
      .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
      .renderArea = {.offset = {0, 0}, .extent = m_Context->Swapchain.Extent},
      .layerCount = 1,
      .colorAttachmentCount = static_cast<uint32_t>(colorAttachments.size()),
      .pColorAttachments = colorAttachments.data(),
      .pDepthAttachment = &depthAttachment,
  };

  vkCmdBeginRendering(frame.CommandBuffer, &renderingInfo);

  VkViewport viewport{
      .x = 0.0f,
      .y = 0.0f,
      .width = static_cast<float>(m_Context->Swapchain.Extent.width),
      .height = static_cast<float>(m_Context->Swapchain.Extent.height),
      .minDepth = 0.0f,
      .maxDepth = 1.0f,
  };
  vkCmdSetViewport(frame.CommandBuffer, 0, 1, &viewport);

  VkRect2D scissor{
      .offset = {0, 0},
      .extent = m_Context->Swapchain.Extent,
  };
  vkCmdSetScissor(frame.CommandBuffer, 0, 1, &scissor);

  std::unordered_map<Texture *, VkDescriptorSet> materialDescriptorSets;
  materialDescriptorSets.reserve(renderWorld.OpaqueObjects.size());
  Pipeline *activePipeline = nullptr;

  for (size_t objectIndex = 0; objectIndex < renderWorld.OpaqueObjects.size();
       ++objectIndex) {
    const RenderObject &object = renderWorld.OpaqueObjects[objectIndex];
    if (!object.MeshResource || !object.TextureResource)
      continue;

    const MaterialTemplate *materialTemplate = ResolveMaterialTemplate(object);
    if (!materialTemplate || materialTemplate->GetRenderDomain() !=
                                 MaterialRenderDomain::DeferredOpaque) {
      continue;
    }

    const auto pipelineIt = m_GBufferPipelines.find(materialTemplate);
    if (pipelineIt == m_GBufferPipelines.end()) {
      throw std::runtime_error("Material pipeline was not prepared");
    }

    Pipeline *objectPipeline = pipelineIt->second.get();
    if (activePipeline != objectPipeline) {
      activePipeline = objectPipeline;
      vkCmdBindPipeline(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                        activePipeline->Handle);
      vkCmdBindDescriptorSets(
          frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
          activePipeline->Layout, MaterialShaderContract::FrameDescriptorSet, 1,
          &m_MaterialFrameDescriptorSets[m_FrameIndex], 0, nullptr);
    }

    MaterialObjectPushConstants push{
        .Model = object.Transform,
        .Color = object.Color,
        .Metadata = glm::uvec4(object.EntityID,
                               static_cast<uint32_t>(objectIndex), 0u, 0u),
    };

    vkCmdPushConstants(frame.CommandBuffer, activePipeline->Layout,
                       VK_SHADER_STAGE_VERTEX_BIT |
                           VK_SHADER_STAGE_FRAGMENT_BIT,
                       0, sizeof(MaterialObjectPushConstants), &push);

    VkBuffer vertexBuffer = object.MeshResource->GetVertexBuffer()->Get();
    constexpr VkDeviceSize vertexOffset = 0;
    vkCmdBindVertexBuffers(frame.CommandBuffer, 0, 1, &vertexBuffer,
                           &vertexOffset);
    vkCmdBindIndexBuffer(frame.CommandBuffer,
                         object.MeshResource->GetIndexBuffer()->Get(), 0,
                         object.MeshResource->GetIndexBuffer()->GetIndexType());

    VkDescriptorSet materialSet = VK_NULL_HANDLE;
    const auto existingSet =
        materialDescriptorSets.find(object.TextureResource);
    if (existingSet != materialDescriptorSets.end()) {
      materialSet = existingSet->second;
    } else {
      VkDescriptorSetAllocateInfo allocateInfo{
          .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
          .descriptorPool = m_MaterialDescriptorPools[m_FrameIndex],
          .descriptorSetCount = 1,
          .pSetLayouts = &m_MaterialDescriptorSetLayout,
      };
      if (vkAllocateDescriptorSets(m_Context->Device, &allocateInfo,
                                   &materialSet) != VK_SUCCESS) {
        throw std::runtime_error("Failed to allocate material descriptor set");
      }

      VkDescriptorImageInfo textureInfo{
          .sampler = object.TextureResource->GetSampler(),
          .imageView = object.TextureResource->GetImageView(),
          .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
      };
      VkDescriptorBufferInfo materialBufferInfo{
          .buffer = frame.MaterialBuffer->Get(),
          .offset = 0,
          .range = frame.MaterialBuffer->GetSize(),
      };
      std::array<VkWriteDescriptorSet, 2> writes{
          VkWriteDescriptorSet{
              .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
              .dstSet = materialSet,
              .dstBinding = 0,
              .descriptorCount = 1,
              .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
              .pImageInfo = &textureInfo,
          },
          VkWriteDescriptorSet{
              .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
              .dstSet = materialSet,
              .dstBinding = 1,
              .descriptorCount = 1,
              .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
              .pBufferInfo = &materialBufferInfo,
          },
      };
      vkUpdateDescriptorSets(m_Context->Device,
                             static_cast<uint32_t>(writes.size()),
                             writes.data(), 0, nullptr);
      materialDescriptorSets.emplace(object.TextureResource, materialSet);
    }

    vkCmdBindDescriptorSets(
        frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
        activePipeline->Layout, MaterialShaderContract::MaterialDescriptorSet,
        1, &materialSet, 0, nullptr);

    vkCmdDrawIndexed(frame.CommandBuffer, object.MeshResource->GetIndexCount(),
                     1, 0, 0, 0);
  }

  vkCmdEndRendering(frame.CommandBuffer);
}

void Renderer::RecordDeferredLightingPass(FrameData &frame,
                                          const RenderWorld &renderWorld,
                                          const RenderView &view) {
  ZoneScopedN("Record Deferred Lighting Pass");

  GBuffer &gbuffer = frame.GeometryBuffer;

  TransitionImageLayout(
      frame.CommandBuffer, gbuffer.AlbedoMetallic.GetImage(),
      VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_2_SHADER_READ_BIT,
      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);

  TransitionImageLayout(
      frame.CommandBuffer, gbuffer.NormalRoughness.GetImage(),
      VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_2_SHADER_READ_BIT,
      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);

  TransitionImageLayout(frame.CommandBuffer, gbuffer.Depth.GetImage(),
                        VK_IMAGE_ASPECT_DEPTH_BIT,
                        VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                        VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
                        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                        VK_ACCESS_2_SHADER_READ_BIT |
                            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT,
                        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                            VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                            VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                            VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT);

  TransitionImageLayout(
      frame.CommandBuffer, gbuffer.EntityID.GetImage(),
      VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_2_SHADER_READ_BIT,
      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);

  TransitionImageLayout(frame.CommandBuffer, frame.SceneColor.Color.GetImage(),
                        VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, {},
                        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);

  VkClearValue clearColor{
      .color = {{0.14f, 0.14f, 0.14f, 1.0f}},
  };
  VkRenderingAttachmentInfo colorAttachment{
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = frame.SceneColor.Color.GetView(),
      .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .clearValue = clearColor,
  };

  VkRenderingInfo renderingInfo{
      .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
      .renderArea = {.offset = {0, 0}, .extent = m_Context->Swapchain.Extent},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &colorAttachment,
  };

  vkCmdBeginRendering(frame.CommandBuffer, &renderingInfo);
  vkCmdBindPipeline(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    m_DeferredLightingPipeline.Handle);

  VkViewport viewport{
      .x = 0.0f,
      .y = 0.0f,
      .width = static_cast<float>(m_Context->Swapchain.Extent.width),
      .height = static_cast<float>(m_Context->Swapchain.Extent.height),
      .minDepth = 0.0f,
      .maxDepth = 1.0f,
  };
  vkCmdSetViewport(frame.CommandBuffer, 0, 1, &viewport);

  VkRect2D scissor{
      .offset = {0, 0},
      .extent = m_Context->Swapchain.Extent,
  };
  vkCmdSetScissor(frame.CommandBuffer, 0, 1, &scissor);

  vkCmdBindDescriptorSets(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                          m_DeferredLightingPipeline.Layout, 0, 1,
                          &m_GBufferDescriptorSets[m_FrameIndex], 0, nullptr);

  DeferredLightingPushConstants pushConstants{
      .InverseViewProjection =
          glm::inverse(view.Camera.Proj * view.Camera.View),
      .LightDirection = glm::vec4(0.0f, -1.0f, 0.0f, 0.0f),
      .LightColorIntensity = glm::vec4(0.0f),
      .Settings = glm::vec4(0.15f, 0.0f, 0.0f, 0.0f),
      .LightCounts = glm::uvec4(
          static_cast<uint32_t>(
              std::min(renderWorld.PointLights.size(),
                       static_cast<size_t>(MAX_POINT_LIGHTS))),
          static_cast<uint32_t>(std::min(renderWorld.SpotLights.size(),
                                         static_cast<size_t>(MAX_SPOT_LIGHTS))),
          m_LightTileCountX, m_LightTileCountY),
      .CameraPosition = glm::inverse(view.Camera.View)[3],
  };

  if (!renderWorld.DirectionalLights.empty()) {
    const DirectionalLightData &light = renderWorld.DirectionalLights.front();
    pushConstants.LightDirection = light.Direction;
    pushConstants.LightColorIntensity = light.ColorIntensity;
    pushConstants.Settings.y = 1.0f;
  }

  vkCmdPushConstants(frame.CommandBuffer, m_DeferredLightingPipeline.Layout,
                     VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pushConstants),
                     &pushConstants);

  vkCmdDraw(frame.CommandBuffer, 3, 1, 0, 0);
  vkCmdEndRendering(frame.CommandBuffer);
}

void Renderer::RecordTiledLightCullingPass(FrameData &frame,
                                           const RenderWorld &renderWorld,
                                           const RenderView &view) {
  ZoneScopedN("Record Tiled Light Culling Pass");

  vkCmdBindPipeline(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                    m_TiledLightCullingPipeline.Handle);
  vkCmdBindDescriptorSets(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                          m_TiledLightCullingPipeline.Layout, 0, 1,
                          &m_GBufferDescriptorSets[m_FrameIndex], 0, nullptr);

  const uint32_t pointLightCount = static_cast<uint32_t>(std::min(
      renderWorld.PointLights.size(), static_cast<size_t>(MAX_POINT_LIGHTS)));
  const uint32_t spotLightCount = static_cast<uint32_t>(std::min(
      renderWorld.SpotLights.size(), static_cast<size_t>(MAX_SPOT_LIGHTS)));
  TiledLightCullingPushConstants pushConstants{
      .ViewProjection = view.Camera.Proj * view.Camera.View,
      .ProjectionScreen = glm::vec4(
          glm::abs(view.Camera.Proj[0][0]), glm::abs(view.Camera.Proj[1][1]),
          static_cast<float>(m_Context->Swapchain.Extent.width),
          static_cast<float>(m_Context->Swapchain.Extent.height)),
      .LightGrid = glm::uvec4(pointLightCount, m_LightTileCountX,
                              m_LightTileCountY, MAX_POINT_LIGHTS_PER_TILE),
      .SpotLightGrid =
          glm::uvec4(spotLightCount, MAX_SPOT_LIGHTS_PER_TILE, 0u, 0u),
  };
  vkCmdPushConstants(frame.CommandBuffer, m_TiledLightCullingPipeline.Layout,
                     VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pushConstants),
                     &pushConstants);

  vkCmdDispatch(frame.CommandBuffer, m_LightTileCountX, m_LightTileCountY, 1);

  std::array<VkBufferMemoryBarrier2, 4> bufferBarriers{
      VkBufferMemoryBarrier2{
          .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2,
          .srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
          .srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT,
          .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
          .dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
          .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
          .buffer = frame.TilePointLightCounts->Get(),
          .offset = 0,
          .size = VK_WHOLE_SIZE,
      },
      VkBufferMemoryBarrier2{
          .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2,
          .srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
          .srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT,
          .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
          .dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
          .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
          .buffer = frame.TilePointLightIndices->Get(),
          .offset = 0,
          .size = VK_WHOLE_SIZE,
      },
      VkBufferMemoryBarrier2{
          .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2,
          .srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
          .srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT,
          .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
          .dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
          .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
          .buffer = frame.TileSpotLightCounts->Get(),
          .offset = 0,
          .size = VK_WHOLE_SIZE,
      },
      VkBufferMemoryBarrier2{
          .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2,
          .srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
          .srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT,
          .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
          .dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
          .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
          .buffer = frame.TileSpotLightIndices->Get(),
          .offset = 0,
          .size = VK_WHOLE_SIZE,
      },
  };
  VkDependencyInfo dependencyInfo{
      .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
      .bufferMemoryBarrierCount = static_cast<uint32_t>(bufferBarriers.size()),
      .pBufferMemoryBarriers = bufferBarriers.data(),
  };
  vkCmdPipelineBarrier2(frame.CommandBuffer, &dependencyInfo);
}

void Renderer::RecordToneMappingPass(FrameData &frame, const RenderView &view) {
  ZoneScopedN("Record Tone Mapping Pass");

  TransitionImageLayout(
      frame.CommandBuffer, frame.SceneColor.Color.GetImage(),
      VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_2_SHADER_READ_BIT,
      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);

  TransitionImageLayout(frame.CommandBuffer,
                        m_Context->Swapchain.Images[m_ImageIndex],
                        VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, {},
                        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);

  VkClearValue clearColor{
      .color = {{0.0f, 0.0f, 0.0f, 1.0f}},
  };
  VkRenderingAttachmentInfo colorAttachment{
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = m_Context->Swapchain.ImageViews[m_ImageIndex],
      .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .clearValue = clearColor,
  };

  VkRenderingInfo renderingInfo{
      .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
      .renderArea = {.offset = {0, 0}, .extent = m_Context->Swapchain.Extent},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &colorAttachment,
  };

  vkCmdBeginRendering(frame.CommandBuffer, &renderingInfo);
  vkCmdBindPipeline(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    m_ToneMappingPipeline.Handle);

  VkViewport viewport{
      .x = 0.0f,
      .y = 0.0f,
      .width = static_cast<float>(m_Context->Swapchain.Extent.width),
      .height = static_cast<float>(m_Context->Swapchain.Extent.height),
      .minDepth = 0.0f,
      .maxDepth = 1.0f,
  };
  vkCmdSetViewport(frame.CommandBuffer, 0, 1, &viewport);

  VkRect2D scissor{
      .offset = {0, 0},
      .extent = m_Context->Swapchain.Extent,
  };
  vkCmdSetScissor(frame.CommandBuffer, 0, 1, &scissor);

  vkCmdBindDescriptorSets(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                          m_ToneMappingPipeline.Layout, 0, 1,
                          &m_ToneMappingDescriptorSets[m_FrameIndex], 0,
                          nullptr);

  ToneMappingPushConstants pushConstants{
      .Exposure = std::max(view.Exposure, 0.0f),
  };
  vkCmdPushConstants(frame.CommandBuffer, m_ToneMappingPipeline.Layout,
                     VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pushConstants),
                     &pushConstants);

  vkCmdDraw(frame.CommandBuffer, 3, 1, 0, 0);
  vkCmdEndRendering(frame.CommandBuffer);
}

void Renderer::RecordGBufferDebugPass(FrameData &frame,
                                      const RenderView &view) {
  ZoneScopedN("Record GBuffer Debug Pass");

  GBuffer &gbuffer = frame.GeometryBuffer;

  TransitionImageLayout(
      frame.CommandBuffer, gbuffer.AlbedoMetallic.GetImage(),
      VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_2_SHADER_READ_BIT,
      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);

  TransitionImageLayout(
      frame.CommandBuffer, gbuffer.EntityID.GetImage(),
      VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_2_SHADER_READ_BIT,
      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);

  TransitionImageLayout(
      frame.CommandBuffer, gbuffer.NormalRoughness.GetImage(),
      VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_2_SHADER_READ_BIT,
      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);

  TransitionImageLayout(frame.CommandBuffer, gbuffer.Depth.GetImage(),
                        VK_IMAGE_ASPECT_DEPTH_BIT,
                        VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                        VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
                        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                        VK_ACCESS_2_SHADER_READ_BIT |
                            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT,
                        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                            VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                            VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                            VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT);

  TransitionImageLayout(frame.CommandBuffer,
                        m_Context->Swapchain.Images[m_ImageIndex],
                        VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, {},
                        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);

  VkClearValue clearColor{
      .color = {{0.0f, 0.0f, 0.0f, 1.0f}},
  };
  VkRenderingAttachmentInfo colorAttachment{
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = m_Context->Swapchain.ImageViews[m_ImageIndex],
      .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .clearValue = clearColor,
  };

  VkRenderingInfo renderingInfo{
      .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
      .renderArea = {.offset = {0, 0}, .extent = m_Context->Swapchain.Extent},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &colorAttachment,
  };

  vkCmdBeginRendering(frame.CommandBuffer, &renderingInfo);
  vkCmdBindPipeline(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    m_GBufferDebugPipeline.Handle);

  VkViewport viewport{
      .x = 0.0f,
      .y = 0.0f,
      .width = static_cast<float>(m_Context->Swapchain.Extent.width),
      .height = static_cast<float>(m_Context->Swapchain.Extent.height),
      .minDepth = 0.0f,
      .maxDepth = 1.0f,
  };
  vkCmdSetViewport(frame.CommandBuffer, 0, 1, &viewport);

  VkRect2D scissor{
      .offset = {0, 0},
      .extent = m_Context->Swapchain.Extent,
  };
  vkCmdSetScissor(frame.CommandBuffer, 0, 1, &scissor);

  vkCmdBindDescriptorSets(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                          m_GBufferDebugPipeline.Layout, 0, 1,
                          &m_GBufferDescriptorSets[m_FrameIndex], 0, nullptr);

  GBufferDebugPushConstants pushConstants{
      .InverseProjection = glm::inverse(view.Camera.Proj),
      .NearPlane = view.Camera.NearPlane,
      .FarPlane = view.Camera.FarPlane,
      .ViewMode = static_cast<uint32_t>(view.GBufferView),
  };
  vkCmdPushConstants(frame.CommandBuffer, m_GBufferDebugPipeline.Layout,
                     VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pushConstants),
                     &pushConstants);

  vkCmdDraw(frame.CommandBuffer, 3, 1, 0, 0);
  vkCmdEndRendering(frame.CommandBuffer);
}

void Renderer::RecordGridPass(FrameData &frame, const RenderView &view) {
  ZoneScopedN("Record Grid Pass");

  VkRenderingAttachmentInfo colorAttachment{
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = m_Context->Swapchain.ImageViews[m_ImageIndex],
      .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
  };

  VkRenderingAttachmentInfo depthAttachment{
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = frame.GeometryBuffer.Depth.GetView(),
      .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
      .storeOp = VK_ATTACHMENT_STORE_OP_NONE,
  };

  VkRenderingInfo renderingInfo{
      .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
      .renderArea = {.offset = {0, 0}, .extent = m_Context->Swapchain.Extent},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &colorAttachment,
      .pDepthAttachment = &depthAttachment,
  };

  vkCmdBeginRendering(frame.CommandBuffer, &renderingInfo);
  vkCmdBindPipeline(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    m_GridPipeline.Handle);

  VkViewport viewport{
      .x = 0.0f,
      .y = 0.0f,
      .width = static_cast<float>(m_Context->Swapchain.Extent.width),
      .height = static_cast<float>(m_Context->Swapchain.Extent.height),
      .minDepth = 0.0f,
      .maxDepth = 1.0f,
  };
  vkCmdSetViewport(frame.CommandBuffer, 0, 1, &viewport);

  VkRect2D scissor{
      .offset = {0, 0},
      .extent = m_Context->Swapchain.Extent,
  };
  vkCmdSetScissor(frame.CommandBuffer, 0, 1, &scissor);

  const glm::mat4 viewProjection = view.Camera.Proj * view.Camera.View;
  GridPushConstants pushConstants{
      .ViewProjection = viewProjection,
      .InverseViewProjection = glm::inverse(viewProjection),
  };
  vkCmdPushConstants(frame.CommandBuffer, m_GridPipeline.Layout,
                     VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                     0, sizeof(pushConstants), &pushConstants);

  vkCmdDraw(frame.CommandBuffer, 6, 1, 0, 0);
  vkCmdEndRendering(frame.CommandBuffer);
}

void Renderer::RecordTransparentPass(FrameData &frame,
                                     const RenderWorld &renderWorld) {
  ZoneScopedN("Record Transparent Pass");

  if (renderWorld.TransparentObjects.empty()) {
    return;
  }

  TransitionImageLayout(frame.CommandBuffer, frame.SceneColor.Color.GetImage(),
                        VK_IMAGE_ASPECT_COLOR_BIT,
                        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT |
                            VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);

  TransitionImageLayout(
      frame.CommandBuffer, frame.GeometryBuffer.EntityID.GetImage(),
      VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
      VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ACCESS_2_SHADER_READ_BIT,
      VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT |
          VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);

  std::array<VkRenderingAttachmentInfo, 2> colorAttachments{
      VkRenderingAttachmentInfo{
          .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
          .imageView = frame.SceneColor.Color.GetView(),
          .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
          .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
          .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      },
      VkRenderingAttachmentInfo{
          .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
          .imageView = frame.GeometryBuffer.EntityID.GetView(),
          .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
          .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
          .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      },
  };
  VkRenderingAttachmentInfo depthAttachment{
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = frame.GeometryBuffer.Depth.GetView(),
      .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
      .storeOp = VK_ATTACHMENT_STORE_OP_NONE,
  };
  VkRenderingInfo renderingInfo{
      .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
      .renderArea = {.offset = {0, 0}, .extent = m_Context->Swapchain.Extent},
      .layerCount = 1,
      .colorAttachmentCount = static_cast<uint32_t>(colorAttachments.size()),
      .pColorAttachments = colorAttachments.data(),
      .pDepthAttachment = &depthAttachment,
  };

  vkCmdBeginRendering(frame.CommandBuffer, &renderingInfo);

  VkViewport viewport{
      .x = 0.0f,
      .y = 0.0f,
      .width = static_cast<float>(m_Context->Swapchain.Extent.width),
      .height = static_cast<float>(m_Context->Swapchain.Extent.height),
      .minDepth = 0.0f,
      .maxDepth = 1.0f,
  };
  vkCmdSetViewport(frame.CommandBuffer, 0, 1, &viewport);

  VkRect2D scissor{
      .offset = {0, 0},
      .extent = m_Context->Swapchain.Extent,
  };
  vkCmdSetScissor(frame.CommandBuffer, 0, 1, &scissor);

  std::unordered_map<Texture *, VkDescriptorSet> materialDescriptorSets;
  materialDescriptorSets.reserve(renderWorld.TransparentObjects.size());
  Pipeline *activePipeline = nullptr;
  const size_t materialOffset = renderWorld.OpaqueObjects.size();

  for (size_t objectIndex = 0;
       objectIndex < renderWorld.TransparentObjects.size(); ++objectIndex) {
    const RenderObject &object = renderWorld.TransparentObjects[objectIndex];
    if (!object.MeshResource || !object.TextureResource) {
      continue;
    }

    const MaterialTemplate *materialTemplate = ResolveMaterialTemplate(object);
    if (!materialTemplate || materialTemplate->GetRenderDomain() !=
                                 MaterialRenderDomain::ForwardTransparent) {
      continue;
    }

    const auto pipelineIt = m_TransparentPipelines.find(materialTemplate);
    if (pipelineIt == m_TransparentPipelines.end()) {
      throw std::runtime_error(
          "Transparent material pipeline was not prepared");
    }

    Pipeline *objectPipeline = pipelineIt->second.get();
    if (activePipeline != objectPipeline) {
      activePipeline = objectPipeline;
      vkCmdBindPipeline(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                        activePipeline->Handle);
      vkCmdBindDescriptorSets(
          frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
          activePipeline->Layout, MaterialShaderContract::FrameDescriptorSet, 1,
          &m_MaterialFrameDescriptorSets[m_FrameIndex], 0, nullptr);
      vkCmdBindDescriptorSets(
          frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
          activePipeline->Layout, MaterialShaderContract::SceneDescriptorSet, 1,
          &m_TransparentSceneDescriptorSets[m_FrameIndex], 0, nullptr);
    }

    const uint32_t materialIndex =
        static_cast<uint32_t>(materialOffset + objectIndex);
    MaterialObjectPushConstants push{
        .Model = object.Transform,
        .Color = object.Color,
        .Metadata = glm::uvec4(object.EntityID, materialIndex, 0u, 0u),
    };
    vkCmdPushConstants(frame.CommandBuffer, activePipeline->Layout,
                       VK_SHADER_STAGE_VERTEX_BIT |
                           VK_SHADER_STAGE_FRAGMENT_BIT,
                       0, sizeof(MaterialObjectPushConstants), &push);

    VkBuffer vertexBuffer = object.MeshResource->GetVertexBuffer()->Get();
    constexpr VkDeviceSize vertexOffset = 0;
    vkCmdBindVertexBuffers(frame.CommandBuffer, 0, 1, &vertexBuffer,
                           &vertexOffset);
    vkCmdBindIndexBuffer(frame.CommandBuffer,
                         object.MeshResource->GetIndexBuffer()->Get(), 0,
                         object.MeshResource->GetIndexBuffer()->GetIndexType());

    VkDescriptorSet materialSet = VK_NULL_HANDLE;
    const auto existingSet =
        materialDescriptorSets.find(object.TextureResource);
    if (existingSet != materialDescriptorSets.end()) {
      materialSet = existingSet->second;
    } else {
      VkDescriptorSetAllocateInfo allocateInfo{
          .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
          .descriptorPool = m_MaterialDescriptorPools[m_FrameIndex],
          .descriptorSetCount = 1,
          .pSetLayouts = &m_MaterialDescriptorSetLayout,
      };
      if (vkAllocateDescriptorSets(m_Context->Device, &allocateInfo,
                                   &materialSet) != VK_SUCCESS) {
        throw std::runtime_error(
            "Failed to allocate transparent material descriptor set");
      }

      VkDescriptorImageInfo textureInfo{
          .sampler = object.TextureResource->GetSampler(),
          .imageView = object.TextureResource->GetImageView(),
          .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
      };
      VkDescriptorBufferInfo materialBufferInfo{
          .buffer = frame.MaterialBuffer->Get(),
          .offset = 0,
          .range = frame.MaterialBuffer->GetSize(),
      };
      std::array<VkWriteDescriptorSet, 2> writes{
          VkWriteDescriptorSet{
              .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
              .dstSet = materialSet,
              .dstBinding = 0,
              .descriptorCount = 1,
              .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
              .pImageInfo = &textureInfo,
          },
          VkWriteDescriptorSet{
              .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
              .dstSet = materialSet,
              .dstBinding = 1,
              .descriptorCount = 1,
              .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
              .pBufferInfo = &materialBufferInfo,
          },
      };
      vkUpdateDescriptorSets(m_Context->Device,
                             static_cast<uint32_t>(writes.size()),
                             writes.data(), 0, nullptr);
      materialDescriptorSets.emplace(object.TextureResource, materialSet);
    }

    vkCmdBindDescriptorSets(
        frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
        activePipeline->Layout, MaterialShaderContract::MaterialDescriptorSet,
        1, &materialSet, 0, nullptr);

    vkCmdDrawIndexed(frame.CommandBuffer, object.MeshResource->GetIndexCount(),
                     1, 0, 0, 0);
  }

  vkCmdEndRendering(frame.CommandBuffer);

  TransitionImageLayout(
      frame.CommandBuffer, frame.GeometryBuffer.EntityID.GetImage(),
      VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_2_SHADER_READ_BIT,
      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
}

void Renderer::RecordSelectionMaskPass(FrameData &frame,
                                       const RenderWorld &renderWorld,
                                       const RenderView &view) {
  ZoneScopedN("Record Selection Mask Pass");

  if (view.SelectedEntity == Entity::NULL_ENTITY)
    return;

  const RenderObject *selectedObject = nullptr;
  const auto findSelected = [&selectedObject, &view](const auto &objects) {
    const auto object = std::find_if(
        objects.begin(), objects.end(), [&view](const RenderObject &candidate) {
          return candidate.EntityID == view.SelectedEntity;
        });
    if (object != objects.end())
      selectedObject = &*object;
  };

  findSelected(renderWorld.OpaqueObjects);
  if (!selectedObject)
    findSelected(renderWorld.TransparentObjects);

  TransitionImageLayout(frame.CommandBuffer, frame.SelectionMask.GetImage(),
                        VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, {},
                        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);

  VkClearValue clearMask{
      .color = {.uint32 = {Entity::NULL_ENTITY, 0, 0, 0}},
  };
  VkRenderingAttachmentInfo maskAttachment{
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = frame.SelectionMask.GetView(),
      .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .clearValue = clearMask,
  };
  VkRenderingInfo renderingInfo{
      .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
      .renderArea = {.offset = {0, 0}, .extent = m_Context->Swapchain.Extent},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &maskAttachment,
  };

  vkCmdBeginRendering(frame.CommandBuffer, &renderingInfo);

  if (selectedObject && selectedObject->MeshResource) {
    VkViewport viewport{
        .x = 0.0f,
        .y = 0.0f,
        .width = static_cast<float>(m_Context->Swapchain.Extent.width),
        .height = static_cast<float>(m_Context->Swapchain.Extent.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f,
    };
    vkCmdSetViewport(frame.CommandBuffer, 0, 1, &viewport);

    VkRect2D scissor{
        .offset = {0, 0},
        .extent = m_Context->Swapchain.Extent,
    };
    vkCmdSetScissor(frame.CommandBuffer, 0, 1, &scissor);

    vkCmdBindPipeline(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                      m_SelectionMaskPipeline.Handle);
    vkCmdBindDescriptorSets(
        frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
        m_SelectionMaskPipeline.Layout,
        MaterialShaderContract::FrameDescriptorSet, 1,
        &m_MaterialFrameDescriptorSets[m_FrameIndex], 0, nullptr);

    MaterialObjectPushConstants push{
        .Model = selectedObject->Transform,
        .Color = selectedObject->Color,
        .Metadata = glm::uvec4(selectedObject->EntityID, 0u, 0u, 0u),
    };
    vkCmdPushConstants(frame.CommandBuffer, m_SelectionMaskPipeline.Layout,
                       VK_SHADER_STAGE_VERTEX_BIT |
                           VK_SHADER_STAGE_FRAGMENT_BIT,
                       0, sizeof(MaterialObjectPushConstants), &push);

    VkBuffer vertexBuffer =
        selectedObject->MeshResource->GetVertexBuffer()->Get();
    constexpr VkDeviceSize vertexOffset = 0;
    vkCmdBindVertexBuffers(frame.CommandBuffer, 0, 1, &vertexBuffer,
                           &vertexOffset);
    vkCmdBindIndexBuffer(
        frame.CommandBuffer,
        selectedObject->MeshResource->GetIndexBuffer()->Get(), 0,
        selectedObject->MeshResource->GetIndexBuffer()->GetIndexType());
    vkCmdDrawIndexed(frame.CommandBuffer,
                     selectedObject->MeshResource->GetIndexCount(), 1, 0, 0, 0);
  }

  vkCmdEndRendering(frame.CommandBuffer);

  TransitionImageLayout(
      frame.CommandBuffer, frame.SelectionMask.GetImage(),
      VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_2_SHADER_READ_BIT,
      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
}

void Renderer::RecordOutlinePass(FrameData &frame, const RenderView &view) {
  ZoneScopedN("Record Outline Pass");

  VkRenderingAttachmentInfo colorAttachment{
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = m_Context->Swapchain.ImageViews[m_ImageIndex],
      .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
  };

  VkRenderingInfo renderingInfo{
      .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
      .renderArea =
          {
              .offset = {0, 0},
              .extent = m_Context->Swapchain.Extent,
          },
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &colorAttachment,
  };

  vkCmdBeginRendering(frame.CommandBuffer, &renderingInfo);
  const uint32_t selectedEntity = view.SelectedEntity;

  if (selectedEntity != Entity::NULL_ENTITY) {
    vkCmdBindPipeline(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                      m_OutlinePipeline.Handle);

    VkViewport viewport{
        .width = static_cast<float>(m_Context->Swapchain.Extent.width),
        .height = static_cast<float>(m_Context->Swapchain.Extent.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f,
    };
    vkCmdSetViewport(frame.CommandBuffer, 0, 1, &viewport);

    VkRect2D scissor{
        .extent = m_Context->Swapchain.Extent,
    };
    vkCmdSetScissor(frame.CommandBuffer, 0, 1, &scissor);

    vkCmdBindDescriptorSets(frame.CommandBuffer,
                            VK_PIPELINE_BIND_POINT_GRAPHICS,
                            m_OutlinePipeline.Layout, 0, 1,
                            &m_OutlineDescriptorSets[m_FrameIndex], 0, nullptr);

    OutlinePushConstants pushConstants{
        .Color = {1.0f, 0.6f, 0.0f},
        .EntityID = selectedEntity,
        .ThicknessPX = 2,
    };
    vkCmdPushConstants(frame.CommandBuffer, m_OutlinePipeline.Layout,
                       VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pushConstants),
                       &pushConstants);

    vkCmdDraw(frame.CommandBuffer, 3, 1, 0, 0);
  }

  vkCmdEndRendering(frame.CommandBuffer);
}

void Renderer::UpdateOutlineDescriptorSets() {
  for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
    VkDescriptorImageInfo imageInfo{
        .sampler = m_OutlineSampler,
        .imageView = m_Frames[i].SelectionMask.GetView(),
        .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
    };
    VkWriteDescriptorSet write{
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_OutlineDescriptorSets[i],
        .dstBinding = 0,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .pImageInfo = &imageInfo,
    };
    vkUpdateDescriptorSets(m_Context->Device, 1, &write, 0, nullptr);
  }
}

void Renderer::UpdateGBufferDescriptorSets() {
  for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
    const GBuffer &gbuffer = m_Frames[i].GeometryBuffer;

    std::array<VkDescriptorImageInfo, 4> imageInfos{
        VkDescriptorImageInfo{
            .sampler = m_GBufferSampler,
            .imageView = gbuffer.AlbedoMetallic.GetView(),
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        },
        VkDescriptorImageInfo{
            .sampler = m_GBufferSampler,
            .imageView = gbuffer.NormalRoughness.GetView(),
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        },
        VkDescriptorImageInfo{
            .sampler = m_GBufferSampler,
            .imageView = gbuffer.Depth.GetView(),
            .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
        },
        VkDescriptorImageInfo{
            .sampler = m_GBufferSampler,
            .imageView = gbuffer.EntityID.GetView(),
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        },
    };

    VkDescriptorBufferInfo pointLightBufferInfo{
        .buffer = m_Frames[i].PointLightBuffer->Get(),
        .offset = 0,
        .range = m_Frames[i].PointLightBuffer->GetSize(),
    };
    VkDescriptorBufferInfo spotLightBufferInfo{
        .buffer = m_Frames[i].SpotLightBuffer->Get(),
        .offset = 0,
        .range = m_Frames[i].SpotLightBuffer->GetSize(),
    };
    VkDescriptorBufferInfo tilePointLightCountBufferInfo{
        .buffer = m_Frames[i].TilePointLightCounts->Get(),
        .offset = 0,
        .range = m_Frames[i].TilePointLightCounts->GetSize(),
    };
    VkDescriptorBufferInfo tilePointLightIndexBufferInfo{
        .buffer = m_Frames[i].TilePointLightIndices->Get(),
        .offset = 0,
        .range = m_Frames[i].TilePointLightIndices->GetSize(),
    };
    VkDescriptorBufferInfo tileSpotLightCountBufferInfo{
        .buffer = m_Frames[i].TileSpotLightCounts->Get(),
        .offset = 0,
        .range = m_Frames[i].TileSpotLightCounts->GetSize(),
    };
    VkDescriptorBufferInfo tileSpotLightIndexBufferInfo{
        .buffer = m_Frames[i].TileSpotLightIndices->Get(),
        .offset = 0,
        .range = m_Frames[i].TileSpotLightIndices->GetSize(),
    };
    VkDescriptorBufferInfo directionalShadowBufferInfo{
        .buffer = m_Frames[i].DirectionalShadowBuffer->Get(),
        .offset = 0,
        .range = sizeof(DirectionalShadowData),
    };
    VkDescriptorImageInfo directionalShadowImageInfo{
        .sampler = m_DirectionalShadowSampler,
        .imageView = m_Frames[i].DirectionalShadowMap.GetView(),
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
    };
    VkDescriptorBufferInfo spotShadowBufferInfo{
        .buffer = m_Frames[i].SpotShadowBuffer->Get(),
        .offset = 0,
        .range = sizeof(SpotShadowData),
    };
    VkDescriptorImageInfo spotShadowImageInfo{
        .sampler = m_DirectionalShadowSampler,
        .imageView = m_Frames[i].SpotShadowMaps.GetView(),
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
    };
    VkDescriptorBufferInfo pointShadowBufferInfo{
        .buffer = m_Frames[i].PointShadowBuffer->Get(),
        .offset = 0,
        .range = sizeof(PointShadowData),
    };
    VkDescriptorImageInfo pointShadowImageInfo{
        .sampler = m_PointShadowSampler,
        .imageView = m_Frames[i].PointShadowMaps.GetView(),
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
    };

    std::array<VkWriteDescriptorSet, 16> writes{};
    for (uint32_t binding = 0; binding < imageInfos.size(); ++binding) {
      writes[binding] = {
          .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
          .dstSet = m_GBufferDescriptorSets[i],
          .dstBinding = binding,
          .descriptorCount = 1,
          .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
          .pImageInfo = &imageInfos[binding],
      };
    }
    writes[4] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_GBufferDescriptorSets[i],
        .dstBinding = 4,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .pBufferInfo = &pointLightBufferInfo,
    };
    writes[5] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_GBufferDescriptorSets[i],
        .dstBinding = 5,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .pBufferInfo = &spotLightBufferInfo,
    };
    writes[6] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_GBufferDescriptorSets[i],
        .dstBinding = 6,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .pBufferInfo = &tilePointLightCountBufferInfo,
    };
    writes[7] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_GBufferDescriptorSets[i],
        .dstBinding = 7,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .pBufferInfo = &tilePointLightIndexBufferInfo,
    };
    writes[8] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_GBufferDescriptorSets[i],
        .dstBinding = 8,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .pBufferInfo = &tileSpotLightCountBufferInfo,
    };
    writes[9] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_GBufferDescriptorSets[i],
        .dstBinding = 9,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .pBufferInfo = &tileSpotLightIndexBufferInfo,
    };
    writes[10] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_GBufferDescriptorSets[i],
        .dstBinding = 10,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
        .pBufferInfo = &directionalShadowBufferInfo,
    };
    writes[11] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_GBufferDescriptorSets[i],
        .dstBinding = 11,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .pImageInfo = &directionalShadowImageInfo,
    };
    writes[12] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_GBufferDescriptorSets[i],
        .dstBinding = 12,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
        .pBufferInfo = &spotShadowBufferInfo,
    };
    writes[13] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_GBufferDescriptorSets[i],
        .dstBinding = 13,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .pImageInfo = &spotShadowImageInfo,
    };
    writes[14] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_GBufferDescriptorSets[i],
        .dstBinding = 14,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
        .pBufferInfo = &pointShadowBufferInfo,
    };
    writes[15] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_GBufferDescriptorSets[i],
        .dstBinding = 15,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .pImageInfo = &pointShadowImageInfo,
    };

    vkUpdateDescriptorSets(m_Context->Device,
                           static_cast<uint32_t>(writes.size()), writes.data(),
                           0, nullptr);
  }
}

void Renderer::UpdateTransparentSceneDescriptorSets() {
  for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
    FrameData &frame = m_Frames[i];
    std::array<VkDescriptorBufferInfo, 6> bufferInfos{
        VkDescriptorBufferInfo{
            .buffer = frame.PointLightBuffer->Get(),
            .offset = 0,
            .range = frame.PointLightBuffer->GetSize(),
        },
        VkDescriptorBufferInfo{
            .buffer = frame.SpotLightBuffer->Get(),
            .offset = 0,
            .range = frame.SpotLightBuffer->GetSize(),
        },
        VkDescriptorBufferInfo{
            .buffer = frame.TilePointLightCounts->Get(),
            .offset = 0,
            .range = frame.TilePointLightCounts->GetSize(),
        },
        VkDescriptorBufferInfo{
            .buffer = frame.TilePointLightIndices->Get(),
            .offset = 0,
            .range = frame.TilePointLightIndices->GetSize(),
        },
        VkDescriptorBufferInfo{
            .buffer = frame.TileSpotLightCounts->Get(),
            .offset = 0,
            .range = frame.TileSpotLightCounts->GetSize(),
        },
        VkDescriptorBufferInfo{
            .buffer = frame.TileSpotLightIndices->Get(),
            .offset = 0,
            .range = frame.TileSpotLightIndices->GetSize(),
        },
    };

    VkDescriptorBufferInfo directionalShadowBufferInfo{
        .buffer = frame.DirectionalShadowBuffer->Get(),
        .offset = 0,
        .range = sizeof(DirectionalShadowData),
    };
    VkDescriptorImageInfo directionalShadowImageInfo{
        .sampler = m_DirectionalShadowSampler,
        .imageView = frame.DirectionalShadowMap.GetView(),
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
    };
    VkDescriptorBufferInfo spotShadowBufferInfo{
        .buffer = frame.SpotShadowBuffer->Get(),
        .offset = 0,
        .range = sizeof(SpotShadowData),
    };
    VkDescriptorImageInfo spotShadowImageInfo{
        .sampler = m_DirectionalShadowSampler,
        .imageView = frame.SpotShadowMaps.GetView(),
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
    };
    VkDescriptorBufferInfo pointShadowBufferInfo{
        .buffer = frame.PointShadowBuffer->Get(),
        .offset = 0,
        .range = sizeof(PointShadowData),
    };
    VkDescriptorImageInfo pointShadowImageInfo{
        .sampler = m_PointShadowSampler,
        .imageView = frame.PointShadowMaps.GetView(),
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
    };

    std::array<VkWriteDescriptorSet, 12> writes{};
    for (uint32_t bindingIndex = 0; bindingIndex < 6; ++bindingIndex) {
      writes[bindingIndex] = {
          .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
          .dstSet = m_TransparentSceneDescriptorSets[i],
          .dstBinding = bindingIndex,
          .descriptorCount = 1,
          .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
          .pBufferInfo = &bufferInfos[bindingIndex],
      };
    }
    writes[6] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_TransparentSceneDescriptorSets[i],
        .dstBinding = 6,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
        .pBufferInfo = &directionalShadowBufferInfo,
    };
    writes[7] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_TransparentSceneDescriptorSets[i],
        .dstBinding = 7,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .pImageInfo = &directionalShadowImageInfo,
    };
    writes[8] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_TransparentSceneDescriptorSets[i],
        .dstBinding = MaterialShaderContract::SceneSpotShadowDataBinding,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
        .pBufferInfo = &spotShadowBufferInfo,
    };
    writes[9] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_TransparentSceneDescriptorSets[i],
        .dstBinding = MaterialShaderContract::SceneSpotShadowMapBinding,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .pImageInfo = &spotShadowImageInfo,
    };
    writes[10] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_TransparentSceneDescriptorSets[i],
        .dstBinding = MaterialShaderContract::ScenePointShadowDataBinding,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
        .pBufferInfo = &pointShadowBufferInfo,
    };
    writes[11] = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_TransparentSceneDescriptorSets[i],
        .dstBinding = MaterialShaderContract::ScenePointShadowMapBinding,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .pImageInfo = &pointShadowImageInfo,
    };
    vkUpdateDescriptorSets(m_Context->Device,
                           static_cast<uint32_t>(writes.size()), writes.data(),
                           0, nullptr);
  }
}

void Renderer::UpdateMaterialShaderData(const RenderWorld &renderWorld,
                                        const RenderView &view) {
  const size_t renderObjectCount =
      renderWorld.OpaqueObjects.size() + renderWorld.TransparentObjects.size();
  if (renderObjectCount > MAX_RENDER_OBJECTS) {
    throw std::runtime_error("RenderWorld exceeds material buffer capacity");
  }

  const float width = static_cast<float>(m_Context->Swapchain.Extent.width);
  const float height = static_cast<float>(m_Context->Swapchain.Extent.height);
  const uint32_t pointLightCount = static_cast<uint32_t>(std::min(
      renderWorld.PointLights.size(), static_cast<size_t>(MAX_POINT_LIGHTS)));
  const uint32_t spotLightCount = static_cast<uint32_t>(std::min(
      renderWorld.SpotLights.size(), static_cast<size_t>(MAX_SPOT_LIGHTS)));
  MaterialFrameData frameData{
      .View = view.Camera.View,
      .Projection = view.Camera.Proj,
      .ViewProjection = view.Camera.Proj * view.Camera.View,
      .CameraPositionTime =
          glm::vec4(glm::vec3(glm::inverse(view.Camera.View)[3]), view.Time),
      .ViewportSize =
          glm::vec4(width, height, width > 0.0f ? 1.0f / width : 0.0f,
                    height > 0.0f ? 1.0f / height : 0.0f),
      .DirectionalLightDirection = glm::vec4(0.0f, -1.0f, 0.0f, 0.0f),
      .DirectionalLightColorIntensity = glm::vec4(0.0f),
      .LightingSettings = glm::vec4(0.15f, 0.0f, 0.0f, 0.0f),
      .LightCounts = glm::uvec4(pointLightCount, spotLightCount,
                                m_LightTileCountX, m_LightTileCountY),
  };

  if (!renderWorld.DirectionalLights.empty()) {
    frameData.DirectionalLightDirection =
        renderWorld.DirectionalLights.front().Direction;
    frameData.DirectionalLightColorIntensity =
        renderWorld.DirectionalLights.front().ColorIntensity;
    frameData.LightingSettings.y = 1.0f;
  }

  FrameData &frame = m_Frames[m_FrameIndex];
  frame.MaterialFrameBuffer->Update(&frameData, sizeof(frameData));

  m_MaterialUploadData.clear();
  m_MaterialUploadData.resize(renderObjectCount);

  const auto uploadQueue = [this](const std::vector<RenderObject> &objects,
                                  size_t destinationOffset) {
    for (size_t i = 0; i < objects.size(); ++i) {
      const RenderObject &object = objects[i];
      GPUMaterialData &material = m_MaterialUploadData[destinationOffset + i];
      material = GPUMaterialData{};

      const MaterialTemplate *materialTemplate =
          ResolveMaterialTemplate(object);
      if (!materialTemplate) {
        throw std::runtime_error(
            "Render object has no material and StandardPBR is unavailable");
      }

      const auto &definitions = materialTemplate->GetDescription().Parameters;
      for (size_t parameterIndex = 0; parameterIndex < definitions.size();
           ++parameterIndex) {
        const MaterialParameterValue *value =
            object.Material ? object.Material->GetParameter(parameterIndex)
                            : &definitions[parameterIndex].DefaultValue;
        if (value) {
          material.Parameters[parameterIndex] = PackMaterialParameter(*value);
        }
      }
    }
  };

  uploadQueue(renderWorld.OpaqueObjects, 0);
  uploadQueue(renderWorld.TransparentObjects, renderWorld.OpaqueObjects.size());

  frame.MaterialBuffer->Update(m_MaterialUploadData.data(),
                               m_MaterialUploadData.size() *
                                   sizeof(GPUMaterialData));
}

void Renderer::UpdateSpotShadowData(const RenderWorld &renderWorld) {
  const size_t spotLightCount = std::min(renderWorld.SpotLights.size(),
                                         static_cast<size_t>(MAX_SPOT_LIGHTS));

  m_SpotLightUploadData.assign(renderWorld.SpotLights.begin(),
                               renderWorld.SpotLights.begin() + spotLightCount);
  m_SpotShadowData = SpotShadowData{};

  uint32_t shadowSlot = 0;
  for (SpotLightData &light : m_SpotLightUploadData) {
    light.ShadowSettings.y = -1.0f;
    if (light.ShadowSettings.x < 0.5f || shadowSlot >= MAX_SPOT_SHADOWS) {
      continue;
    }

    const glm::vec3 position = glm::vec3(light.PositionRange);
    glm::vec3 direction = glm::vec3(light.DirectionInnerConeCos);
    const float directionLength = glm::length(direction);
    const float range = light.PositionRange.w;
    if (directionLength < 0.0001f || range <= 0.02f) {
      continue;
    }
    direction /= directionLength;

    const float outerConeCos =
        glm::clamp(light.OuterConeCos.x, -0.9999f, 0.9999f);
    const float fieldOfView =
        glm::clamp(2.0f * glm::acos(outerConeCos), glm::radians(1.0f),
                   glm::radians(178.0f));
    const float nearPlane = glm::max(0.01f, glm::min(0.1f, range * 0.01f));
    const glm::vec3 up =
        std::abs(glm::dot(direction, glm::vec3(0.0f, 1.0f, 0.0f))) > 0.99f
            ? glm::vec3(1.0f, 0.0f, 0.0f)
            : glm::vec3(0.0f, 1.0f, 0.0f);

    const glm::mat4 lightView = glm::lookAt(position, position + direction, up);
    glm::mat4 lightProjection =
        glm::perspective(fieldOfView, 1.0f, nearPlane, range);
    lightProjection[1][1] *= -1.0f;

    m_SpotShadowData.ViewProjections[shadowSlot] = lightProjection * lightView;
    light.ShadowSettings.y = static_cast<float>(shadowSlot);
    ++shadowSlot;
  }

  m_SpotShadowData.Settings =
      glm::vec4(static_cast<float>(shadowSlot),
                1.0f / static_cast<float>(SPOT_SHADOW_RESOLUTION), 0.0f, 0.0f);
  m_Frames[m_FrameIndex].SpotShadowBuffer->Update(&m_SpotShadowData,
                                                  sizeof(m_SpotShadowData));
}

void Renderer::UpdatePointShadowData(const RenderWorld &renderWorld) {
  const size_t pointLightCount = std::min(renderWorld.PointLights.size(),
                                          static_cast<size_t>(MAX_POINT_LIGHTS));
  m_PointLightUploadData.assign(renderWorld.PointLights.begin(),
                                renderWorld.PointLights.begin() +
                                    pointLightCount);
  m_PointShadowData = PointShadowData{};
  m_PointShadowViewProjections = {};

  constexpr std::array<glm::vec3, 6> directions{
      glm::vec3(1.0f, 0.0f, 0.0f),  glm::vec3(-1.0f, 0.0f, 0.0f),
      glm::vec3(0.0f, 1.0f, 0.0f),  glm::vec3(0.0f, -1.0f, 0.0f),
      glm::vec3(0.0f, 0.0f, 1.0f),  glm::vec3(0.0f, 0.0f, -1.0f),
  };
  constexpr std::array<glm::vec3, 6> upVectors{
      glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f),
      glm::vec3(0.0f, 0.0f, 1.0f),  glm::vec3(0.0f, 0.0f, -1.0f),
      glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f),
  };

  uint32_t shadowSlot = 0;
  for (PointLightData &light : m_PointLightUploadData) {
    light.ShadowSettings.y = -1.0f;
    const float range = light.PositionRange.w;
    if (light.ShadowSettings.x < 0.5f || shadowSlot >= MAX_POINT_SHADOWS ||
        range <= POINT_SHADOW_NEAR_PLANE) {
      continue;
    }

    const glm::vec3 position = glm::vec3(light.PositionRange);
    glm::mat4 projection = glm::perspective(
        glm::radians(90.0f), 1.0f, POINT_SHADOW_NEAR_PLANE, range);
    projection[1][1] *= -1.0f;

    for (uint32_t face = 0; face < 6; ++face) {
      m_PointShadowViewProjections[shadowSlot][face] =
          projection *
          glm::lookAt(position, position + directions[face], upVectors[face]);
    }
    light.ShadowSettings.y = static_cast<float>(shadowSlot);
    ++shadowSlot;
  }

  m_PointShadowData.Settings =
      glm::vec4(static_cast<float>(shadowSlot),
                1.0f / static_cast<float>(POINT_SHADOW_RESOLUTION),
                POINT_SHADOW_NEAR_PLANE, 0.0f);
  m_Frames[m_FrameIndex].PointShadowBuffer->Update(&m_PointShadowData,
                                                   sizeof(m_PointShadowData));
}

void Renderer::UpdateLightBuffers(const RenderWorld &renderWorld) {
  FrameData &frame = m_Frames[m_FrameIndex];

  const size_t pointLightCount = m_PointLightUploadData.size();
  const size_t spotLightCount = m_SpotLightUploadData.size();

  frame.PointLightBuffer->Update(m_PointLightUploadData.data(),
                                 pointLightCount * sizeof(PointLightData));
  frame.SpotLightBuffer->Update(m_SpotLightUploadData.data(),
                                spotLightCount * sizeof(SpotLightData));
}

void Renderer::UpdateToneMappingDescriptorSets() {
  for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
    VkDescriptorImageInfo imageInfo{
        .sampler = m_ToneMappingSampler,
        .imageView = m_Frames[i].SceneColor.Color.GetView(),
        .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
    };
    VkWriteDescriptorSet write{
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_ToneMappingDescriptorSets[i],
        .dstBinding = 0,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .pImageInfo = &imageInfo,
    };
    vkUpdateDescriptorSets(m_Context->Device, 1, &write, 0, nullptr);
  }
}

void Renderer::Resize() {
  if (m_Context->Swapchain.Extent.width == 0 ||
      m_Context->Swapchain.Extent.height == 0) {
    return;
  }

  vkDeviceWaitIdle(m_Context->Device);
  m_Context->RecreateSwapchain();

  CreateGBufferImages();
  CreateHDRSceneColorImages();
  CreateSelectionMaskImages();
  CreateTiledLightCullingBuffers();

  UpdateGBufferDescriptorSets();
  UpdateTransparentSceneDescriptorSets();
  UpdateToneMappingDescriptorSets();
  UpdateOutlineDescriptorSets();

  m_Resized = false;
}

// Event Methods
std::optional<uint32_t> Renderer::PickEntity(int32_t mouseX,
                                             int32_t mouseY) const {
  uint32_t lastFrameIndex =
      (m_FrameIndex + MAX_FRAMES_IN_FLIGHT - 1) % MAX_FRAMES_IN_FLIGHT;
  VkImage pickingImage =
      m_Frames[lastFrameIndex].GeometryBuffer.EntityID.GetImage();

  uint32_t width = m_Context->Swapchain.Extent.width;
  uint32_t height = m_Context->Swapchain.Extent.height;

  VkDeviceSize size = width * height * sizeof(int32_t);

  Buffer stagingBuffer(m_Context, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                           VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

  VkCommandBuffer cmdBuffer = VulkanUtils::BeginSingleTimeCommands(m_Context);

  TransitionImageLayout(
      cmdBuffer, pickingImage, VK_IMAGE_ASPECT_COLOR_BIT,
      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
      VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_2_SHADER_READ_BIT,
      VK_ACCESS_2_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
      VK_PIPELINE_STAGE_2_COPY_BIT);

  VkBufferImageCopy copyRegion{
      .bufferOffset = 0,
      .bufferRowLength = 0,
      .bufferImageHeight = 0,
      .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
      .imageOffset = {0, 0, 0},
      .imageExtent = {width, height, 1},
  };

  vkCmdCopyImageToBuffer(cmdBuffer, pickingImage,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                         stagingBuffer.Get(), 1, &copyRegion);

  VulkanUtils::EndSingleTimeCommands(m_Context, cmdBuffer);

  void *mapped;
  vkMapMemory(m_Context->Device, stagingBuffer.GetMemory(), 0, size, 0,
              &mapped);

  uint32_t *data = static_cast<uint32_t *>(mapped);
  uint32_t entityID = data[mouseY * width + mouseX];
  vkUnmapMemory(m_Context->Device, stagingBuffer.GetMemory());

  INFERNO_LOG_INFO("EntityID:{}", entityID);

  if (entityID == Entity::NULL_ENTITY) {
    return std::nullopt;
  }

  return std::make_optional(entityID);
}

void Renderer::UpdateDebugLineBuffer(
    std::span<const DebugLineVertex> debugLines) {
  const VkDeviceSize requiredSize =
      static_cast<VkDeviceSize>(debugLines.size_bytes());
  auto &vertexBuffer = m_DebugLineVertexBuffers[m_FrameIndex];

  if (!vertexBuffer || vertexBuffer->GetSize() < requiredSize) {
    vertexBuffer =
        MakeScope<VertexBuffer<DebugLineVertex>>(m_Context, requiredSize);
  }

  vertexBuffer->Upload(debugLines.data(), requiredSize);
}

void Renderer::RecordDebugLinePass(FrameData &frame, const RenderView &view) {
  ZoneScopedN("Record Debug Line Pass");

  VkRenderingAttachmentInfo colorAttachment{
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = m_Context->Swapchain.ImageViews[m_ImageIndex],
      .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
  };

  VkRenderingInfo renderingInfo{
      .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
      .renderArea =
          {
              .offset = {0, 0},
              .extent = m_Context->Swapchain.Extent,
          },
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &colorAttachment,
  };

  vkCmdBeginRendering(frame.CommandBuffer, &renderingInfo);

  vkCmdBindPipeline(frame.CommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    m_DebugLinePipeline.Handle);

  VkViewport viewport{
      .x = 0.0f,
      .y = 0.0f,
      .width = static_cast<float>(m_Context->Swapchain.Extent.width),
      .height = static_cast<float>(m_Context->Swapchain.Extent.height),
      .minDepth = 0.0f,
      .maxDepth = 1.0f,
  };
  vkCmdSetViewport(frame.CommandBuffer, 0, 1, &viewport);

  VkRect2D scissor{
      .offset{0, 0},
      .extent = m_Context->Swapchain.Extent,
  };
  vkCmdSetScissor(frame.CommandBuffer, 0, 1, &scissor);

  DebugLinePushConstants push{
      .View = m_ActiveCamera.View,
      .Proj = m_ActiveCamera.Proj,
  };

  vkCmdPushConstants(frame.CommandBuffer, m_DebugLinePipeline.Layout,
                     VK_SHADER_STAGE_VERTEX_BIT, 0,
                     sizeof(DebugLinePushConstants), &push);

  VkBuffer vertexBuffers[] = {m_DebugLineVertexBuffers[m_FrameIndex]->Get()};
  VkDeviceSize offsets[] = {0};
  vkCmdBindVertexBuffers(frame.CommandBuffer, 0, 1, vertexBuffers, offsets);

  vkCmdDraw(frame.CommandBuffer, static_cast<uint32_t>(view.DebugLines.size()),
            1, 0, 0);

  vkCmdEndRendering(frame.CommandBuffer);
}
} // namespace Inferno
