#include "Engine.h"

#include "Inferno/Core/Memory.h"
#include "Inferno/Events/ApplicationEvent.h"
#include "Inferno/Events/Event.h"
#include "Inferno/Events/Input.h"
#include "Inferno/Events/KeyCodes.h"
#include "Inferno/Events/KeyEvent.h"
#include "Inferno/Renderer/Material/BuiltInMaterialTemplates.h"
#include "Inferno/Renderer/Renderer.h"
#include "Inferno/Tools/EditorSystem.h"
#include "Inferno/Utils/DeltaTime.h"
#include "Log.h"

#include <algorithm>
#include <glm/geometric.hpp>
#include <glm/matrix.hpp>
#include <glm/trigonometric.hpp>
#include <tracy/Tracy.hpp>

namespace Inferno {
class FrameLimiter {
public:
  FrameLimiter(double targetFps) {
    setTargetFps(targetFps);
    m_FrameStart = std::chrono::high_resolution_clock::now();
  }

  void setTargetFps(double targetFps) {
    m_TargetFps = targetFps;
    m_TargetDuration = std::chrono::duration<double>(1.0 / targetFps);
  }

  void startFrame() {
    m_FrameStart = std::chrono::high_resolution_clock::now();
  }

  void endFrame() {
    const auto frameEnd = std::chrono::high_resolution_clock::now();
    const auto elapsed = frameEnd - m_FrameStart;

    if (elapsed < m_TargetDuration) {
      const auto remainingTime = m_TargetDuration - elapsed;

      if (remainingTime > std::chrono::microseconds(500)) {
        std::this_thread::sleep_for(remainingTime -
                                    std::chrono::microseconds(500));
      }

      while (std::chrono::high_resolution_clock::now() - m_FrameStart <
             m_TargetDuration) {
#if defined(__GNUC__) || defined(__clang__)
        asm volatile("nop");
#elif defined(_MSC_VER)
        __nop();
#endif
      }
    }
  }

  double getTargetFps() const { return m_TargetFps; }

private:
  double m_TargetFps;
  std::chrono::duration<double> m_TargetDuration;
  std::chrono::high_resolution_clock::time_point m_FrameStart;
};

Engine::Engine() { StartUp(); }

void Engine::StartUp() {
  Log::Init();
  INFERNO_LOG_INFO("Starting Up Engine...");

  m_Window = Window::Create();
  m_Window->SetEventCallback([this](Event &event) { this->OnEvent(event); });
  m_RenderingContext = MakeScope<DeviceContext>();
  m_RenderingContext->StartUp(m_Window->GetNativeWindow());
  m_ResourceManager = MakeScope<ResourceManager>(m_RenderingContext.get());
  m_Renderer = MakeScope<Renderer>(m_RenderingContext.get());
  m_GUISystem = MakeScope<GUISystem>();
  m_GUISystem->StartUp(m_RenderingContext.get(), m_Window.get());
  m_EditorSystem = MakeScope<EditorSystem>();
  m_Renderer->StartUp(m_ResourceManager.get(), m_GUISystem.get());
  m_EditorSystem->StartUp(m_Renderer.get());
  m_EditorCamera = MakeScope<DannyCamera>();
  m_EditorCamera->Init((float)m_Window->GetWidth() /
                       (float)m_Window->GetHeight());
  m_RenderView.Camera = {m_EditorCamera->GetViewMat(),
                         m_EditorCamera->GetProjectionMat()};
  Input::SetWindowHandle(m_Window->GetNativeWindow());
}

void Engine::ShutDown() {
  INFERNO_LOG_INFO("Shutting Down Engine...");
  if (m_ActiveScene) {
    m_ActiveScene->OnDetach();
  }

  m_EditorSystem->ShutDown();
  m_GUISystem->ShutDown();
  m_Renderer->ShutDown();
  m_ResourceManager->UnloadAll();
  m_RenderingContext->ShutDown();
  m_Running = false;
}

void Engine::Run() {
  FrameLimiter limiter(160.0);

  while (m_Running) {
    ZoneScopedN("Frame Start");

    static auto lastTime = std::chrono::high_resolution_clock::now();
    auto currentTime = std::chrono::high_resolution_clock::now();
    float dt = std::chrono::duration<float>(currentTime - lastTime).count();
    lastTime = currentTime;
    const DeltaTime deltaTime = std::min(dt, 0.05f);

    if (!m_Minimized) {
      if (m_NextScene) {
        SwitchScene();
      }

      m_GUISystem->NewFrame();

      switch (m_RuntimeMode) {
      case Inferno::RuntimeMode::EDITOR:
        EDITOR_Update(deltaTime);
        break;
      case Inferno::RuntimeMode::GAME:
        GAME_Update(deltaTime);
        break;
      }

      m_RenderTime += deltaTime.GetSeconds();
      m_RenderView.Time = m_RenderTime;

      if (m_ActiveScene) {
        BuildRenderWorld();
        m_Renderer->Render(m_RenderWorld, m_RenderView);
      }

      m_Window->OnUpdate();
      FrameMark;
    }
  }
  ShutDown();
}

void Engine::OnEvent(Event &event) {
  EventDispatcher dispatcher(event);

  dispatcher.Dispatch<WindowCloseEvent>(
      [this](WindowCloseEvent &event) { return this->OnWindowClosed(event); });

  dispatcher.Dispatch<WindowResizeEvent>(
      [this](WindowResizeEvent &event) { return this->OnWindowResize(event); });

  dispatcher.Dispatch<KeyPressedEvent>([this](KeyPressedEvent &event) {
    if (m_RuntimeMode == RuntimeMode::EDITOR && m_ActiveScene &&
        event.GetKeyCode() == ENGINE_KEY_S &&
        Input::IsKeyDown(ENGINE_KEY_LEFT_CONTROL)) {
      m_ActiveScene->SaveScene();
      return true;
    }

    if (event.GetKeyCode() == ENGINE_KEY_F12) {
      switch (m_RuntimeMode) {
      case Inferno::RuntimeMode::EDITOR:
        OnGameRuntimeStart();
        break;
      case Inferno::RuntimeMode::GAME:
        OnGameRuntimeStop();
        break;
      }
      return true;
    }
    return false;
  });

  switch (m_RuntimeMode) {
  case Inferno::RuntimeMode::EDITOR:
    if (!event.IsHandled()) {
      m_EditorCamera->OnEvent(event);
      m_EditorSystem->OnEvent(event);
    }
    break;
  case Inferno::RuntimeMode::GAME:
    if (!event.IsHandled() && m_ActiveScene) {
      m_ActiveScene->OnEvent(event);
    }
    break;
  }
}

void Engine::EDITOR_Update(DeltaTime deltaTime) {
  m_EditorCamera->OnUpdate(deltaTime);

  const RenderCamera editorCamera = {
      .View = m_EditorCamera->GetViewMat(),
      .Proj = m_EditorCamera->GetProjectionMat(),
      .NearPlane = m_EditorCamera->GetNearPlane(),
      .FarPlane = m_EditorCamera->GetFarPlane(),
  };

  m_RenderView = {
      .Camera = editorCamera,
      .Features = RenderFeature::SCENE | RenderFeature::GRID |
                  RenderFeature::DEBUG_LINES |
                  RenderFeature::SELECTION_OUTLINE | RenderFeature::IMGUI,
  };
  m_EditorSystem->Update(deltaTime, m_ActiveScene->GetEntities(), editorCamera);
  m_RenderView.SelectedEntity = m_EditorSystem->GetSelectedEntity();
  m_RenderView.GBufferView = m_EditorSystem->GetGBufferDebugView();
  m_RenderView.Exposure = m_EditorSystem->GetExposure();
  m_DebugLineVertices.clear();
  m_EditorSystem->AppendDebugLines(m_ActiveScene->GetEntities(),
                                   m_DebugLineVertices);
  m_RenderView.DebugLines = m_DebugLineVertices;
}

void Engine::GAME_Update(DeltaTime deltaTime) {
  if (!m_ActiveScene) {
    INFERNO_LOG_WARN("Active Scene Is Not Set");
    return;
  }

  m_ActiveScene->OnUpdate(deltaTime);
  m_ActiveScene->UpdateComponents(deltaTime);

  // Safe null checks for game camera during gameplay
  if (auto activeCamera = m_ActiveScene->GetActiveCamera()) {
    if (auto cameraComponent = activeCamera->GetComponent<CameraComponent>()) {
      const Camera &camera = cameraComponent->GetCamera();
      m_RenderView = {
          .Camera = {cameraComponent->GetViewMatrix(),
                     cameraComponent->GetProjectionMatrix(), camera.GetNear(),
                     camera.GetFar()},
          .Features = RenderFeature::SCENE | RenderFeature::IMGUI,
      };
    } else {
      INFERNO_LOG_ERROR("Active Camera Has No Camera Component");
    }
  }
}

void Engine::BuildRenderWorld() {
  ZoneScopedN("Build Render World");

  m_FrameArena.Reset();

  const auto &entities = m_ActiveScene->GetEntities();
  auto opaqueObjects =
      m_FrameArena.AllocateArray<RenderObject>(entities.size());
  auto transparentObjects =
      m_FrameArena.AllocateArray<RenderObject>(entities.size());
  auto directionalLights =
      m_FrameArena.AllocateArray<DirectionalLightData>(entities.size());
  auto pointLights = m_FrameArena.AllocateArray<PointLightData>(entities.size());
  auto spotLights = m_FrameArena.AllocateArray<SpotLightData>(entities.size());

  size_t opaqueObjectCount = 0;
  size_t transparentObjectCount = 0;
  size_t directionalLightCount = 0;
  size_t pointLightCount = 0;
  size_t spotLightCount = 0;

  for (Entity *entity : entities) {
    auto *transform = entity->GetComponent<TransformComponent>();
    if (!transform)
      continue;

    auto *directionalLight = entity->GetComponent<DirectionalLightComponent>();
    auto *pointLight = entity->GetComponent<PointLightComponent>();
    auto *spotLight = entity->GetComponent<SpotLightComponent>();

    glm::vec3 direction{0.0f};

    if (directionalLight) {
      direction = glm::normalize(transform->GetRotation() *
                                 glm::vec3(0.0f, 0.0f, -1.0f));

      directionalLights[directionalLightCount++] = {
          .Direction = glm::vec4(direction, 0.0f),
          .ColorIntensity = glm::vec4(directionalLight->GetColor(),
                                      directionalLight->GetIntensity()),
          .ShadowSettings =
              glm::vec4(directionalLight->GetCastShadows() ? 1.0f : 0.0f,
                        directionalLight->GetShadowDistance(),
                        directionalLight->GetShadowBias(),
                        directionalLight->GetShadowNormalBias()),
          .ShadowFilterSettings =
              glm::vec4(directionalLight->GetShadowFilterRadius(),
                        directionalLight->GetShadowStrength(), 0.0f, 0.0f),
      };
    }

    if (pointLight) {
      pointLights[pointLightCount++] = {
          .PositionRange =
              glm::vec4(transform->GetPosition(), pointLight->GetRange()),
          .ColorIntensity =
              glm::vec4(pointLight->GetColor(), pointLight->GetIntensity()),
          .Shape = glm::vec4(pointLight->GetSourceRadius(), 0.0f, 0.0f, 0.0f),
          .ShadowSettings = glm::vec4(
              pointLight->GetCastShadows() ? 1.0f : 0.0f, -1.0f,
              pointLight->GetShadowBias(), pointLight->GetShadowNormalBias()),
          .ShadowFilterSettings =
              glm::vec4(pointLight->GetShadowFilterRadius(),
                        pointLight->GetShadowStrength(), 0.0f, 0.0f),
      };
    }

    if (spotLight) {
      direction = glm::normalize(transform->GetRotation() *
                                 glm::vec3(0.0f, -1.0f, 0.0f));

      const float innerConeCos =
          glm::cos(glm::radians(spotLight->GetInnerConeAngleDegrees()));
      const float outerConeCos =
          glm::cos(glm::radians(spotLight->GetOuterConeAngleDegrees()));

      spotLights[spotLightCount++] = {
          .PositionRange =
              glm::vec4(transform->GetPosition(), spotLight->GetRange()),
          .DirectionInnerConeCos = glm::vec4(direction, innerConeCos),
          .ColorIntensity =
              glm::vec4(spotLight->GetColor(), spotLight->GetIntensity()),
          .OuterConeCos =
              glm::vec4(outerConeCos, spotLight->GetConeFalloffExponent(),
                        spotLight->GetSourceRadius(), 0.0f),
          .ShadowSettings = glm::vec4(spotLight->GetCastShadows() ? 1.0f : 0.0f,
                                      -1.0f, spotLight->GetShadowBias(),
                                      spotLight->GetShadowNormalBias()),
          .ShadowFilterSettings =
              glm::vec4(spotLight->GetShadowFilterRadius(),
                        spotLight->GetShadowStrength(), 0.0f, 0.0f),
      };
    }

    auto *meshComponent = entity->GetComponent<MeshComponent>();
    if (!meshComponent)
      continue;

    const Mesh *mesh = meshComponent->GetMesh();
    Texture *texture = meshComponent->GetTexture();
    auto *colorComponent = entity->GetComponent<ColorComponent>();
    auto *materialComponent = entity->GetComponent<MaterialComponent>();

    if (materialComponent && !materialComponent->GetMaterialInstance()) {
      const MaterialTemplate *standardTemplate =
          m_ResourceManager->GetMaterialTemplateRegistry().Find(
              BuiltInMaterialTemplates::StandardPBRName);
      if (!standardTemplate) {
        throw std::runtime_error(
            "StandardPBR material template is not registered");
      }
      materialComponent->EnsureMaterialInstance(*standardTemplate);
    }

    if (!mesh)
      continue;

    if (!texture) {
      texture = m_ResourceManager->GetDefaultWhiteTexture();
    }

    if (!texture)
      continue;

    RenderObject renderObject{
        .Transform = transform->GetTransformmatrix(),
        .Color = colorComponent ? colorComponent->GetColor() : glm::vec4(1.0f),
        .MeshResource = mesh,
        .TextureResource = texture,
        .Material = materialComponent ? materialComponent->GetMaterialInstance()
                                      : nullptr,
        .EntityID = entity->GetID(),
    };

    const MaterialInstance *material = renderObject.Material;
    if (material && material->GetTemplate().GetRenderDomain() ==
                        MaterialRenderDomain::ForwardTransparent) {
      transparentObjects[transparentObjectCount++] = renderObject;
    } else {
      opaqueObjects[opaqueObjectCount++] = renderObject;
    }
  }

  m_RenderWorld.OpaqueObjects = opaqueObjects.first(opaqueObjectCount);
  m_RenderWorld.TransparentObjects =
      transparentObjects.first(transparentObjectCount);
  m_RenderWorld.DirectionalLights =
      directionalLights.first(directionalLightCount);
  m_RenderWorld.PointLights = pointLights.first(pointLightCount);
  m_RenderWorld.SpotLights = spotLights.first(spotLightCount);

  // Conventional alpha blending is order-dependent. Keep transparent objects
  // contiguous and draw their origins from farthest to nearest.
  const glm::vec3 cameraPosition =
      glm::vec3(glm::inverse(m_RenderView.Camera.View)[3]);
  std::stable_sort(
      m_RenderWorld.TransparentObjects.begin(),
      m_RenderWorld.TransparentObjects.end(),
      [&cameraPosition](const RenderObject &left, const RenderObject &right) {
        const glm::vec3 leftOffset =
            glm::vec3(left.Transform[3]) - cameraPosition;
        const glm::vec3 rightOffset =
            glm::vec3(right.Transform[3]) - cameraPosition;
        return glm::dot(leftOffset, leftOffset) >
               glm::dot(rightOffset, rightOffset);
      });
}

void Engine::SwitchScene() {
  if (m_ActiveScene) {
    m_ActiveScene->OnDetach();
  }

  m_SceneSnapshop = nullptr;

  m_ActiveScene = std::move(m_NextScene);
  m_NextScene = nullptr;

  m_ActiveScene->SetResourceManager(m_ResourceManager.get());
  m_ActiveScene->SetEventCallback([this](Event &e) { this->OnEvent(e); });
  m_ActiveScene->LoadScene();
  m_ActiveScene->OnAttach();

  CollectUnusedResources();
}

void Engine::CollectUnusedResources() {
  // RenderWorld stores non-owning resource pointers from the previous frame.
  m_RenderWorld = {};

  // Resource destruction is safe only after all submitted GPU work completes.
  m_Renderer->WaitIdle();
  const size_t collectedCount = m_ResourceManager->CollectUnusedResources();

  if (collectedCount > 0) {
    INFERNO_LOG_INFO("Collected {} unused resources", collectedCount);
  }
}

void Engine::QueueActiveScene(Scope<Scene> scene) {
  m_NextScene = std::move(scene);
}

bool Engine::OnWindowClosed(WindowCloseEvent &event) {
  m_Running = false;
  return true;
}

bool Engine::OnWindowResize(WindowResizeEvent &event) {
  if (event.GetWidth() == 0 || event.GetHeight() == 0) {
    m_Minimized = true;
    return false;
  }
  m_Minimized = false;
  m_Renderer->SignalResize();
  m_EditorCamera->SetViewPortSize((float)event.GetWidth(),
                                  (float)event.GetHeight());

  if (m_ActiveScene) {
    m_ActiveScene->SetViewPortSize((float)event.GetWidth(),
                                   (float)event.GetHeight());
  }

  return false;
}

void Engine::OnGameRuntimeStart() {
  if (!m_ActiveScene) {
    INFERNO_LOG_ERROR("[OnRuntimeStart] Active Scene is Not set");
    return;
  }

  m_ActiveScene->OnDetach();

  m_SceneSnapshop = std::move(m_ActiveScene);

  m_ActiveScene = m_SceneSnapshop->Clone();

  m_ActiveScene->SetResourceManager(m_ResourceManager.get());
  m_ActiveScene->SetEventCallback([this](Event &e) { this->OnEvent(e); });

  m_ActiveScene->OnAttach();

  m_ActiveScene->SetViewPortSize((float)m_Window->GetWidth(),
                                 (float)m_Window->GetHeight());

  m_RuntimeMode = RuntimeMode::GAME;

  INFERNO_LOG_INFO("Started Gameplay Runtime");
}

void Engine::OnGameRuntimeStop() {
  if (!m_SceneSnapshop) {
    INFERNO_LOG_ERROR("[OnRuntimeStop] Scene Snapshot has not been created");
    return;
  }

  // 1. Shut down live gameplay systems (stop sounds, physics, scripts)
  if (m_ActiveScene) {
    m_ActiveScene->OnDetach();
  }

  // 2. Restore unmutated Editor Scene snapshot (deletes mutated gameplay scene)
  m_ActiveScene = std::move(m_SceneSnapshop);
  m_SceneSnapshop = nullptr;

  // 3. Re-bind engine pointers & callbacks to restored editor instance
  m_ActiveScene->SetResourceManager(m_ResourceManager.get());
  m_ActiveScene->SetEventCallback([this](Event &e) { this->OnEvent(e); });

  // 4. Re-initialize editor systems / gizmos
  m_ActiveScene->OnAttach();

  m_RuntimeMode = RuntimeMode::EDITOR;

  CollectUnusedResources();

  INFERNO_LOG_INFO("Stopped Gameplay Runtime");
}
} // namespace Inferno
