cmake_minimum_required(VERSION 3.21)

project(Portal 
		VERSION 1.0 
		DESCRIPTION "Portal demo for omega engine"
		LANGUAGES CXX )

set(CMAKE_INCLUDE_CURRENT_DIR ON)

add_executable(Portal main.cpp)


set_target_properties(Portal PROPERTIES
		CXX_STANDARD 20
		CXX_STANDARD_REQUIRED YES
		CXX_EXTENSIONS NO
		FOLDER "Demo"
		RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin
)

include_directories(Portal PUBLIC
        ${OmegaEngine_SOURCE_DIR}/3rdParty/include
        ../../Engine/include
)
target_link_libraries(Portal oEngine)
target_compile_definitions(Portal PRIVATE IMPORT_ENGINE_LIB)
target_compile_options(Portal PRIVATE -Wno-deprecated-declarations)

# The scene JSON files are copied by their own rules so editing one is
# picked up by the next build even when no C++ changed — a POST_BUILD step
# only runs when the executable relinks.
set(PORTAL_SCENE_COPIES)
foreach(scene portal_scene tunnel_scene showcase_scene)
    set(dst ${CMAKE_SOURCE_DIR}/bin/${scene}.json)
    add_custom_command(
        OUTPUT ${dst}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_SOURCE_DIR}/bin
        COMMAND ${CMAKE_COMMAND} -E copy
            ${CMAKE_CURRENT_SOURCE_DIR}/${scene}.json ${dst}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${scene}.json
        COMMENT "Copying ${scene}.json to bin/"
        VERBATIM
    )
    list(APPEND PORTAL_SCENE_COPIES ${dst})
endforeach()
add_custom_target(PortalScenes ALL DEPENDS ${PORTAL_SCENE_COPIES})
add_dependencies(Portal PortalScenes)

# Ship the portal/core shaders alongside the binary.
add_custom_command(TARGET Portal POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_SOURCE_DIR}/bin
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/Demo/Resources/shaders/portal.vs
        ${CMAKE_SOURCE_DIR}/bin/portal.vs
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/Demo/Resources/shaders/portal.fs
        ${CMAKE_SOURCE_DIR}/bin/portal.fs
    # core.vs has to ship alongside the demo because the shipped
    # bin/resources.zip is stale (no clipping-plane uniforms). FileSystem's
    # `:/` disk overlay picks this file up ahead of the zip.
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/Demo/Resources/shaders/core.vs
        ${CMAKE_SOURCE_DIR}/bin/core.vs
    COMMENT "Copying portal/core shaders to bin directory"
    VERBATIM
)

