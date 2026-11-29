cmake_minimum_required(VERSION 3.31)
project(Game)

add_executable(Game
    src/main.cpp
    src/ShipBuoyancyScript.cpp
    src/ShipBuoyancyScript.h
    src/WaterControllerScript.cpp
    src/WaterControllerScript.h
    src/WaterMaterial.cpp
    src/WaterMaterial.h
)

target_include_directories(Game
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(Game PRIVATE Inferno)

set_target_properties(Game
        PROPERTIES ARCHIVE_OUTPUT_DIRECTORY ${OUTPUT_DIR}/${CMAKE_BUILD_TYPE}/Game
        LIBRARY_OUTPUT_DIRECTORY ${OUTPUT_DIR}/${CMAKE_BUILD_TYPE}/Game
        RUNTIME_OUTPUT_DIRECTORY ${OUTPUT_DIR}/${CMAKE_BUILD_TYPE}/Game)

target_compile_definitions(Game
        PRIVATE
            $<$<CONFIG:Debug>:INFERNO_DEBUG> $<$<CONFIG:Release>:INFERNO_RELEASE>
        )

if(CMAKE_BUILD_TYPE STREQUAL "Debug")

    add_custom_target(CopyAssets ALL
        COMMAND ${CMAKE_COMMAND} -E create_symlink
        ${CMAKE_CURRENT_SOURCE_DIR}/assets
        $<TARGET_FILE_DIR:Game>/assets
        COMMENT "Symlinking assets (Debug mode)..."
    )

else()

    add_custom_target(CopyAssets ALL
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/assets
        $<TARGET_FILE_DIR:Game>/assets
        COMMENT "Copying assets (Release mode)..."
    )

endif()

add_dependencies(Game CopyAssets)
