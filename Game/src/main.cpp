#include "Inferno/Core/Memory.h"
#include "Inferno/ECS/Entity.h"
#include "Inferno/ECS/Scene.h"
#include "Inferno/Events/ApplicationEvent.h"
#include "Inferno/Events/Input.h"
#include "Inferno/Events/KeyCodes.h"
#include "Inferno/Events/KeyEvent.h"
#include "glm/ext/quaternion_trigonometric.hpp"
#include "glm/ext/vector_float3.hpp"
#include "glm/trigonometric.hpp"
#include "Inferno/ECS/NativeScriptComponent.h"
#include "ShipBuoyancyScript.h"
#include "WaterControllerScript.h"
#include "WaterMaterial.h"
#include <Inferno.h>
#include <filesystem>
#include <imgui.h>
#include <iostream>
#include <string_view>
#include <utility>

namespace Inferno {
class GameScene : public Inferno::Scene {
public:
  GameScene(const std::string &name, std::filesystem::path scenePath)
      : Inferno::Scene(name), m_ScenePath(std::move(scenePath)) {
    const bool shipRegistered =
        m_ScriptRegistry.Register<GameContent::ShipBuoyancyScript>(
            "Game.ShipBuoyancy",
            [](const NativeScriptState &state) {
              return MakeScope<GameContent::ShipBuoyancyScript>(
                  state.GetOr<float>("bobHeight", 0.12f),
                  state.GetOr<float>("bobPeriod", 3.4f),
                  state.GetOr<float>("pitchDegrees", 2.0f),
                  state.GetOr<float>("pitchPeriod", 4.6f),
                  state.GetOr<float>("rollDegrees", 4.0f),
                  state.GetOr<float>("rollPeriod", 3.8f));
            },
            [](const GameContent::ShipBuoyancyScript &script) {
              NativeScriptState state;
              state.Set("bobHeight", script.GetBobHeight());
              state.Set("bobPeriod", script.GetBobPeriod());
              state.Set("pitchDegrees", script.GetPitchDegrees());
              state.Set("pitchPeriod", script.GetPitchPeriod());
              state.Set("rollDegrees", script.GetRollDegrees());
              state.Set("rollPeriod", script.GetRollPeriod());
              return state;
            });

    const bool waterRegistered =
        m_ScriptRegistry.Register<GameContent::WaterControllerScript>(
            "Game.WaterController",
            [](const NativeScriptState &state) {
              return MakeScope<GameContent::WaterControllerScript>(
                  state.GetOr<uint32_t>("randomSeed", 0x7A6D31E5u),
                  state.GetOr<float>("holdDuration", 4.0f),
                  state.GetOr<float>("transitionDuration", 4.0f));
            },
            [](const GameContent::WaterControllerScript &script) {
              NativeScriptState state;
              state.Set("randomSeed", script.GetInitialRandomSeed());
              state.Set("holdDuration", script.GetHoldDuration());
              state.Set("transitionDuration", script.GetTransitionDuration());
              return state;
            });

    if (!shipRegistered || !waterRegistered)
      throw std::logic_error("Failed to register Game native scripts");
  }
  virtual ~GameScene() = default;

  Scope<Scene> Clone() override {
    Scope<GameScene> snapshot = MakeScope<GameScene>(m_Name, m_ScenePath);

    snapshot->m_ResourceManager = m_ResourceManager;
    snapshot->m_CallbackFn = m_CallbackFn;

    for (auto entity : m_Entities) {
      Entity *clonedEntity = entity->Clone(snapshot.get());
      snapshot->m_Entities.push_back(clonedEntity);

      if (entity == m_ActiveCamera) {
        snapshot->m_ActiveCamera = clonedEntity;
      }
    }

    return snapshot;
  }

  void OnAttach() override {}

  void OnDetach() override {}

  void OnGuiRender() override {}

  void SaveScene() override {
    const SceneSerializationResult result =
        SceneSerializer::Save(*this, m_ScriptRegistry, m_ScenePath);
    if (!result) {
      GAME_LOG_ERROR("Failed to save scene '{}': {}", m_ScenePath.string(),
                     result.Error);
      return;
    }

    GAME_LOG_INFO("Saved scene to '{}'", m_ScenePath.string());
  }

  void LoadScene() override {
    const MaterialTemplate *waterMaterialTemplate =
        m_ResourceManager->GetMaterialTemplateRegistry().Find(
            GameContent::OceanWaterMaterialName);
    if (!waterMaterialTemplate) {
      MaterialTemplateRegistrationResult registration =
          m_ResourceManager->GetMaterialTemplateRegistry().Register(
              GameContent::CreateOceanWaterMaterial());
      if (!registration) {
        throw std::runtime_error("Failed to register OceanWater material");
      }
      waterMaterialTemplate = registration.Template;
    }

    if (std::filesystem::exists(m_ScenePath)) {
      const SceneSerializationResult result =
          SceneSerializer::Load(*this, *m_ResourceManager, m_ScriptRegistry,
                                m_ScenePath);
      if (!result) {
        throw std::runtime_error("Failed to load scene '" +
                                 m_ScenePath.string() + "': " + result.Error);
      }

      GAME_LOG_INFO("Loaded scene from '{}'", m_ScenePath.string());
      return;
    }

    GAME_LOG_INFO("Scene '{}' does not exist; creating the default scene",
                  m_ScenePath.string());

    // Setting Active Gameplay Camera
    {
      Entity *mainCamera = CreateEntity("MainCamera");
      auto camera = mainCamera->AddComponent<CameraComponent>();
      auto transform = mainCamera->GetComponent<TransformComponent>();

      transform->SetPosition(glm::vec3(0.0f, 1.0f, 3.0f));

      camera->SetPerspective(45.0f, 1920.0f / 1080.0f, 0.1f, 100.0f);
      SetActiveCamera(mainCamera);
    }

    // Adding In Game Entities
    /*
    {
      Entity *knight = CreateEntity("knight");
      auto *transform = knight->AddComponent<TransformComponent>();

      auto rotation = transform->GetRotation();
      glm::quat rotationInc =
          glm::angleAxis(glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
      glm::quat newRotation = rotationInc * rotation;
      transform->SetRotation(newRotation);

      rotation = transform->GetRotation();
      rotationInc =
          glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
      newRotation = rotationInc * rotation;
      transform->SetRotation(newRotation);

      auto newPosition = transform->GetPosition() + glm::vec3(1.0f, 1.0f, 0.0f);
      transform->SetPosition(newPosition);

      auto mesh = m_ResourceManager->Load<Mesh>("zsamo");
      auto texture = m_ResourceManager->Load<Texture>("zsamo");
      knight->AddComponent<MeshComponent>(mesh, texture);
    }

    {
      Entity *knight = CreateEntity("viking");
      auto *transform = knight->AddComponent<TransformComponent>();

      transform->SetScale(glm::vec3(3.0f, 3.0f, 3.0f));

      transform->SetPosition(transform->GetPosition() +
                             glm::vec3(0.0f, 0.0f, -2.0f));

      auto mesh = m_ResourceManager->Load<Mesh>("viking_room");
      auto texture = m_ResourceManager->Load<Texture>("viking_room");
      knight->AddComponent<MeshComponent>(mesh, texture);
    }
    */

    {
      Entity *ship = CreateEntity("ship");
      auto *transform = ship->AddComponent<TransformComponent>();

      /*
      auto rotation = transform->GetRotation();
      glm::quat rotationInc =
          glm::angleAxis(glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
      glm::quat newRotation = rotationInc * rotation;
      transform->SetRotation(newRotation);

      rotation = transform->GetRotation();
      rotationInc =
          glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
      newRotation = rotationInc * rotation;
      transform->SetRotation(newRotation);
      transform->SetPosition(transform->GetPosition() +
                             glm::vec3(0.0f, 0.0f, -3.0f));
      */

      transform->SetScale(glm::vec3(0.3f, 0.3f, 0.3f));

      auto mesh = m_ResourceManager->Load<Mesh>(
          "kenney/Models/OBJ format/ship-pirate-large");
      auto texture =
          m_ResourceManager->Load<Texture>("kenney/Textures/colormap");
      ship->AddComponent<MeshComponent>(mesh, texture);
      ship->AddComponent<NativeScriptComponent>()
          ->AddScript<GameContent::ShipBuoyancyScript>();
    }

    {
      Entity *ship = CreateEntity("ship");
      auto *transform = ship->AddComponent<TransformComponent>();

      transform->SetScale(glm::vec3(0.3f, 0.3f, 0.3f));

      auto mesh = m_ResourceManager->Load<Mesh>(
          "kenney/Models/OBJ format/ship-ghost");
      auto texture =
          m_ResourceManager->Load<Texture>("kenney/Textures/colormap");
      ship->AddComponent<MeshComponent>(mesh, texture);
      ship->AddComponent<NativeScriptComponent>()
          ->AddScript<GameContent::ShipBuoyancyScript>();
    }

    {
        Entity* sun = CreateEntity("sun");
        sun->AddComponent<DirectionalLightComponent>();

        auto* transform = sun->GetComponent<TransformComponent>();
        transform->SetPosition(glm::vec3(-40.0f, 20.0f, 0.0f));
    }

    {
      Entity *island1 = CreateEntity("island1");
      auto *transform = island1->AddComponent<TransformComponent>();

      auto mesh = m_ResourceManager->Load<Mesh>(
          "kenney/Models/OBJ format/patch-sand-foliage");
      auto texture =
          m_ResourceManager->Load<Texture>("kenney/Textures/colormap");
      island1->AddComponent<MeshComponent>(mesh, texture);
    }

    {
      Entity *palm1 = CreateEntity("palm1");
      auto *transform = palm1->AddComponent<TransformComponent>();

      transform->SetPosition(glm::vec3(-6.0f, 0.0f, 0.0f));

      auto mesh =
          m_ResourceManager->Load<Mesh>("kenney/Models/OBJ format/palm-bend");
      auto texture =
          m_ResourceManager->Load<Texture>("kenney/Textures/colormap");
      palm1->AddComponent<MeshComponent>(mesh, texture);
    }

    {
      Entity *cube = CreateEntity("Primitive Cube");
      auto *transform = cube->GetComponent<TransformComponent>();
      transform->SetPosition(glm::vec3(2.0f, 0.5f, -2.0f));

      auto *mesh = m_ResourceManager->LoadPrimitiveMesh({
          .Type = PrimitiveMeshType::Cube,
      });
      auto *texture =
          m_ResourceManager->Load<Texture>("kenney/Textures/colormap");
      cube->AddComponent<MeshComponent>(mesh, texture);
      cube->AddComponent<ColorComponent>(
          glm::vec4(1.0f, 0.45f, 0.2f, 1.0f));
    }

    {
      Entity *plane = CreateEntity("Primitive Plane 10x10");
      auto *transform = plane->GetComponent<TransformComponent>();
      transform->SetPosition(glm::vec3(0.0f, -0.5f, -2.0f));
      transform->SetScale(glm::vec3(6.0f, 1.0f, 6.0f));

      auto *mesh = m_ResourceManager->LoadPrimitiveMesh({
          .Type = PrimitiveMeshType::Plane,
          .PlaneSegmentsX = 10,
          .PlaneSegmentsZ = 10,
      });
      auto *texture =
          m_ResourceManager->Load<Texture>("kenney/Textures/colormap");
      plane->AddComponent<MeshComponent>(mesh, texture);
    }

    {
      Entity *water = CreateEntity("Ocean Water");
      auto *transform = water->GetComponent<TransformComponent>();
      transform->SetPosition(glm::vec3(0.0f, -0.35f, -3.0f));
      transform->SetScale(glm::vec3(20.0f, 1.0f, 20.0f));

      auto *mesh = m_ResourceManager->LoadPrimitiveMesh({
          .Type = PrimitiveMeshType::Plane,
          .PlaneSegmentsX = 500,
          .PlaneSegmentsZ = 500,
      });
      water->AddComponent<MeshComponent>(mesh);
      water->AddComponent<MaterialComponent>(
          MaterialInstance(*waterMaterialTemplate));
      water->AddComponent<NativeScriptComponent>()
          ->AddScript<GameContent::WaterControllerScript>();
    }

    {
      Entity *sphere = CreateEntity("Primitive UV Sphere 32x16");
      auto *transform = sphere->GetComponent<TransformComponent>();
      transform->SetPosition(glm::vec3(-2.0f, 0.5f, -2.0f));
      transform->SetScale(glm::vec3(2.0f));

      auto *mesh = m_ResourceManager->LoadPrimitiveMesh({
          .Type = PrimitiveMeshType::UVSphere,
          .SphereSegments = 32,
          .SphereRings = 16,
      });
      sphere->AddComponent<MeshComponent>(mesh);
      sphere->AddComponent<ColorComponent>(
          glm::vec4(0.25f, 0.6f, 1.0f, 1.0f));
      sphere->AddComponent<MaterialComponent>(0.85f, 0.2f);
    }

    {
      Entity *light = CreateEntity("SpotLight");
      auto *spotlightComponent = light->AddComponent<SpotLightComponent>();
    }

    {
      Entity *light = CreateEntity("PointLight");
      auto *pointlightComponent = light->AddComponent<PointLightComponent>();
    }
  }

  void OnUpdate(DeltaTime deltaTime) override {
    float moveSpeed = 2.0f * deltaTime;
    glm::vec3 movement(0.0f);

    if (Input::IsKeyDown(ENGINE_KEY_LEFT))
      movement.x -= moveSpeed;
    if (Input::IsKeyDown(ENGINE_KEY_RIGHT))
      movement.x += moveSpeed;
    if (Input::IsKeyDown(ENGINE_KEY_UP))
      movement.y += moveSpeed;
    if (Input::IsKeyDown(ENGINE_KEY_DOWN))
      movement.y -= moveSpeed;

    float rotationSpeed = deltaTime * glm::radians(90.0f);
    glm::vec3 rotationAxis(0.0f);

    if (Input::IsKeyDown(ENGINE_KEY_F))
      rotationAxis.x -= 1.0f;
    if (Input::IsKeyDown(ENGINE_KEY_G))
      rotationAxis.x += 1.0f;
    if (Input::IsKeyDown(ENGINE_KEY_H))
      rotationAxis.y -= 1.0f;
    if (Input::IsKeyDown(ENGINE_KEY_J))
      rotationAxis.y += 1.0f;
    if (Input::IsKeyDown(ENGINE_KEY_K))
      rotationAxis.z += 1.0f;
    if (Input::IsKeyDown(ENGINE_KEY_L))
      rotationAxis.z -= 1.0f;

    for (auto &entity : GetEntities()) {
      if (entity->GetName() == "knight") {
        auto transform = entity->GetComponent<TransformComponent>();

        if (glm::length(movement) > 0.0f) {
          transform->SetPosition(transform->GetPosition() + movement);
        }

        if (glm::length(rotationAxis) > 0.0f) {
          glm::vec3 normAxis = glm::normalize(rotationAxis);

          glm::quat deltaRotation = glm::angleAxis(rotationSpeed, normAxis);

          glm::quat currentRotation = transform->GetRotation();
          transform->SetRotation(deltaRotation * currentRotation);
        }
      }
    }
  }

  void OnEvent(Event &event) override {
    EventDispatcher dispatcher(event);

    dispatcher.Dispatch<KeyPressedEvent>([this](KeyPressedEvent &event) {
      if (Input::IsKeyDown(ENGINE_KEY_LEFT_CONTROL)) {
        switch (event.GetKeyCode()) {
        case ENGINE_KEY_GRAVE_ACCENT: {
          SetLightingDebugModeEvent event(0);
          BroadcastEvent(event);
          return true;
        }
        case ENGINE_KEY_1: {
          SetLightingDebugModeEvent event(1);
          BroadcastEvent(event);
          return true;
        }
        case ENGINE_KEY_2: {
          SetLightingDebugModeEvent event(2);
          BroadcastEvent(event);
          return true;
        }
        case ENGINE_KEY_3: {
          SetLightingDebugModeEvent event(3);
          BroadcastEvent(event);
          return true;
        }
        case ENGINE_KEY_4: {
          SetLightingDebugModeEvent event(4);
          BroadcastEvent(event);
          return true;
        }
        }
      }
      return false;
    });
  }

private:
  NativeScriptRegistry m_ScriptRegistry;
  std::filesystem::path m_ScenePath;
};
} // namespace Inferno

int main(int argc, char **argv) {
  std::filesystem::path scenePath = "assets/scenes/GameScene.inferno";

  for (int argumentIndex = 1; argumentIndex < argc; ++argumentIndex) {
    const std::string_view argument(argv[argumentIndex]);
    if (argument == "--help" || argument == "-h") {
      std::cout << "Usage: Game [--scene <path>]\n";
      return 0;
    }

    if (argument == "--scene") {
      if (argumentIndex + 1 >= argc || argv[argumentIndex + 1][0] == '\0') {
        std::cerr << "Game: --scene requires a non-empty path\n";
        return 1;
      }
      scenePath = argv[++argumentIndex];
      continue;
    }

    constexpr std::string_view scenePrefix = "--scene=";
    if (argument.starts_with(scenePrefix)) {
      const std::string_view value = argument.substr(scenePrefix.size());
      if (value.empty()) {
        std::cerr << "Game: --scene requires a non-empty path\n";
        return 1;
      }
      scenePath = value;
      continue;
    }

    std::cerr << "Game: unknown argument '" << argument
              << "'\nUse --help to see available options.\n";
    return 1;
  }

  std::string sceneName = scenePath.stem().string();
  if (sceneName.empty())
    sceneName = "GameScene";

  Inferno::Engine app = Inferno::Engine();
  auto scene = Inferno::MakeScope<Inferno::GameScene>(sceneName, scenePath);
  app.QueueActiveScene(std::move(scene));
  app.Run();
}
