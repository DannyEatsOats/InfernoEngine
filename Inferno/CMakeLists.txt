cmake_minimum_required(VERSION 3.31)
project(Inferno LANGUAGES CXX)

find_package(Vulkan REQUIRED)

add_library(Inferno
    SHARED
        # MAIN ENGINE COMPONENTS
        src/Inferno/Core/Engine.h
        src/Inferno/Core/Engine.cpp
        src/Inferno/Core/Log.h
        src/Inferno/Core/Log.cpp
        src/Inferno/Core/Memory.h
        src/Inferno/Core/Window.h
        src/Inferno/Core/Window.cpp
        src/Inferno/Events/Input.h
        src/Inferno/Events/Input.cpp
        # ENTITY COMPONENTS SYSTEMS
        src/Inferno/ECS/Component.h
        src/Inferno/ECS/Component.cpp
        src/Inferno/ECS/Entity.h
        src/Inferno/ECS/Entity.cpp
        src/Inferno/ECS/NativeScript.h
        src/Inferno/ECS/NativeScript.cpp
        src/Inferno/ECS/NativeScriptComponent.h
        src/Inferno/ECS/NativeScriptComponent.cpp
        src/Inferno/ECS/NativeScriptRegistry.h
        src/Inferno/ECS/NativeScriptRegistry.cpp
        src/Inferno/ECS/Scene.h
        src/Inferno/ECS/Scene.cpp
        src/Inferno/Serialization/SceneSerializer.h
        src/Inferno/Serialization/SceneSerializer.cpp
        # RENDERER
        src/Inferno/Renderer/BoundingBox.h
        src/Inferno/Renderer/Buffer.h
        src/Inferno/Renderer/Buffer.cpp
        src/Inferno/Renderer/Camera.h
        src/Inferno/Renderer/DeviceContext.h
        src/Inferno/Renderer/DeviceContext.cpp
        src/Inferno/Renderer/Image.h
        src/Inferno/Renderer/Image.cpp
        src/Inferno/Renderer/Mesh.h
        src/Inferno/Renderer/Mesh.cpp
        src/Inferno/Renderer/MeshData.h
        src/Inferno/Renderer/Material/BuiltInMaterialTemplates.h
        src/Inferno/Renderer/Material/BuiltInMaterialTemplates.cpp
        src/Inferno/Renderer/Material/MaterialInstance.h
        src/Inferno/Renderer/Material/MaterialInstance.cpp
        src/Inferno/Renderer/Material/MaterialShaderData.h
        src/Inferno/Renderer/Material/MaterialTemplate.h
        src/Inferno/Renderer/Material/MaterialTemplate.cpp
        src/Inferno/Renderer/Material/MaterialTemplateRegistry.h
        src/Inferno/Renderer/Material/MaterialTemplateRegistry.cpp
        src/Inferno/Renderer/PrimitiveMesh.h
        src/Inferno/Renderer/Renderer.h
        src/Inferno/Renderer/Renderer.cpp
        src/Inferno/Renderer/Pipeline.h
        src/Inferno/Renderer/Pipeline.cpp
        src/Inferno/Renderer/RenderGraph.h
        src/Inferno/Renderer/RenderGraph.cpp
        src/Inferno/Resource/Resource.h
        src/Inferno/Resource/ResourceHandle.h
        src/Inferno/Resource/ResourceManager.h
        src/Inferno/Renderer/Shader.h
        src/Inferno/Renderer/Shader.cpp
        src/Inferno/Renderer/Texture.h
        src/Inferno/Renderer/Texture.cpp
        src/Inferno/Renderer/VulkanUtils.h
        src/Inferno/Renderer/VulkanUtils.cpp
        # TOOLS
        src/Inferno/Renderer/Geometry/GeometryGenerator.h
        src/Inferno/Renderer/Geometry/GeometryGenerator.cpp
        src/Inferno/Tools/EditorSystem.h
        src/Inferno/Tools/EditorSystem.cpp
        src/Inferno/Tools/GUISystem.h
        src/Inferno/Tools/GUISystem.cpp
        src/Inferno/Tools/EditorCamera.h
        src/Inferno/Tools/EditorCamera.cpp
        # EVENTS
        src/Inferno/Events/Event.h
        src/Inferno/Events/ApplicationEvent.h
        src/Inferno/Events/KeyEvent.h
        src/Inferno/Events/MouseEvent.h
        src/Inferno/Events/KeyCodes.h
        # UI
        src/Inferno/UI/ComponentUI.h
        src/Inferno/UI/ComponentUI.cpp
        # CORE UTILS
        src/Inferno/Utils/DeltaTime.h
        # VENDOR
        vendor/stb_image_impl/stb_image.cpp
)

set_target_properties(Inferno PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
)

target_include_directories(Inferno
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/vendor/stb_image
)

add_subdirectory(vendor)

target_link_libraries(Inferno
    PUBLIC
        Vulkan::Vulkan
        glfw
        glm::glm
        nlohmann_json::nlohmann_json
        spdlog
        tinyobjloader
        tinygltf
        VMA
        ktx
        imgui
        tracy
        imguizmo
)

target_compile_definitions(Inferno
    PRIVATE
        GLFW_INCLUDE_NONE
        $<$<OR:$<CONFIG:Debug>,$<CONFIG:Profile>>:TRACY_ENABLE>
)

target_compile_definitions(Inferno PUBLIC VK_NO_PROTOTYPES)

set_target_properties(Inferno PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY ${OUTPUT_DIR}/${CMAKE_BUILD_TYPE}/Inferno
        LIBRARY_OUTPUT_DIRECTORY ${OUTPUT_DIR}/${CMAKE_BUILD_TYPE}/Inferno
        RUNTIME_OUTPUT_DIRECTORY ${OUTPUT_DIR}/${CMAKE_BUILD_TYPE}/Inferno
        OUTPUT_NAME Inferno
)

target_precompile_headers(Inferno PRIVATE src/pch.h)
