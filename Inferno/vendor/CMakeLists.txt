cmake_minimum_required(VERSION 3.31)
project(vendor LANGUAGES CXX)

add_subdirectory(glm)

# ------------------------
# JSON
# ------------------------

set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
add_subdirectory(json)

# ------------------------
# spdlog
# ------------------------

add_library(spdlog INTERFACE)

target_include_directories(spdlog INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/spdlog/include
)

# ------------------------
# tinyobjloader
# ------------------------

add_library(tinyobjloader INTERFACE)

target_include_directories(tinyobjloader INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/tinyobjloader
)

# ------------------------
# tinygltf
# ------------------------

add_library(tinygltf INTERFACE)

target_include_directories(tinygltf INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/tinygltf
)

# ------------------------
# Vulkan Memory Allocator
# ------------------------

add_library(VMA INTERFACE)

target_include_directories(VMA INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/VMA/include
)
# ------------------------
# KTX
# ------------------------

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

set(KTX_FEATURE_STATIC_LIBRARY ON CACHE BOOL "" FORCE)
set(KTX_FEATURE_TESTS OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_TOOLS OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_GL_UPLOAD OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_VK_UPLOAD ON CACHE BOOL "" FORCE)

add_subdirectory(ktx)

# ------------------------
# GLFW
# ------------------------

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)

add_subdirectory(glfw)

# ------------------------
# ImGui
# ------------------------

add_library(imgui STATIC
    imgui/imgui.cpp
    imgui/imgui_demo.cpp
    imgui/imgui_draw.cpp
    imgui/imgui_tables.cpp
    imgui/imgui_widgets.cpp

    imgui/backends/imgui_impl_glfw.cpp
    imgui/backends/imgui_impl_vulkan.cpp
)

set_target_properties(imgui PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_compile_definitions(imgui PUBLIC
    IMGUI_IMPL_VULKAN_USE_VOLK
    #VK_NO_PROTOTYPES
)

target_include_directories(imgui PUBLIC
    imgui
    imgui/backends
    ${Vulkan_INCLUDE_DIRS}/volk
)


target_link_libraries(imgui PUBLIC
    glfw
    Vulkan::Vulkan
)

# ------------------------
# ImGuizmo
# ------------------------

add_subdirectory(imguizmo)

set_target_properties(imguizmo PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_link_libraries(imguizmo PUBLIC imgui)

# ------------------------
# Tracy
# ------------------------

add_library(tracy STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/tracy/public/TracyClient.cpp
)

target_include_directories(tracy PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/tracy/public
)

set_target_properties(tracy PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    LINKER_LANGUAGE CXX
    POSITION_INDEPENDENT_CODE ON
)

target_compile_definitions(tracy PUBLIC
    $<$<OR:$<CONFIG:Debug>,$<CONFIG:Profile>>:TRACY_ENABLE>
)
