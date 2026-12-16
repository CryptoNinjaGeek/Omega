cmake_minimum_required(VERSION 3.21)

project(Rooms 
		VERSION 1.0 
		DESCRIPTION "Rooms demo for omega engine - a space-station corridor maze with airlock portals"
		LANGUAGES CXX )

set(CMAKE_INCLUDE_CURRENT_DIR ON)

add_executable(Rooms main.cpp SoldierAvatar.cpp SoldierAvatar.h)


set_target_properties(Rooms PROPERTIES
		CXX_STANDARD 20
		CXX_STANDARD_REQUIRED YES
		CXX_EXTENSIONS NO
		FOLDER "Demo"
		RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin
)

include_directories(Rooms PUBLIC
        ${OmegaEngine_SOURCE_DIR}/3rdParty/include
        ../../Engine/include
)
target_link_libraries(Rooms oEngine)
target_compile_definitions(Rooms PRIVATE IMPORT_ENGINE_LIB)
target_compile_options(Rooms PRIVATE -Wno-deprecated-declarations)

# The scene JSON is copied by its own rule so regenerating it (see
# generate_scene.py) is picked up by the next build even when no C++ changed
# — a POST_BUILD step only runs when the executable relinks.
add_custom_command(
    OUTPUT ${CMAKE_SOURCE_DIR}/bin/rooms_scene.json
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_SOURCE_DIR}/bin
    COMMAND ${CMAKE_COMMAND} -E copy
        ${CMAKE_CURRENT_SOURCE_DIR}/rooms_scene.json
        ${CMAKE_SOURCE_DIR}/bin/rooms_scene.json
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/rooms_scene.json
    COMMENT "Copying rooms_scene.json to bin/"
    VERBATIM
)
add_custom_target(RoomsScene ALL
    DEPENDS ${CMAKE_SOURCE_DIR}/bin/rooms_scene.json)
add_dependencies(Rooms RoomsScene)

# Ship the portal/core shaders alongside the binary.
add_custom_command(TARGET Rooms POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_SOURCE_DIR}/bin
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/Demo/Resources/shaders/portal.vs
        ${CMAKE_SOURCE_DIR}/bin/portal.vs
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/Demo/Resources/shaders/portal.fs
        ${CMAKE_SOURCE_DIR}/bin/portal.fs
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/Demo/Resources/shaders/core.vs
        ${CMAKE_SOURCE_DIR}/bin/core.vs
    COMMENT "Copying portal/core shaders to bin/"
    VERBATIM
)
