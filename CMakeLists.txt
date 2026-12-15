cmake_minimum_required(VERSION 3.21)
project(OmegaEngine)

include("FetchContent")

message(STATUS "${Green} FreeGlut Should Be Downloaded ${ColourReset}")

set(CMAKE_WARN_DEPRECATED OFF CACHE BOOL "" FORCE)
# CMake 4 refuses projects declaring cmake_minimum_required < 3.5, which
# several fetched dependencies (glfw 3.3.8, audeo, ...) still do.
if(NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
endif()
set(CMAKE_POLICY_DEFAULT_CMP0063 "NEW")

FetchContent_Declare(
        reactphysics3d
        GIT_REPOSITORY https://github.com/DanielChappuis/reactphysics3d.git
        GIT_TAG v0.10.0
)

FetchContent_Declare(
        libzip
        GIT_REPOSITORY https://github.com/nih-at/libzip.git
        GIT_TAG v1.10.1
)

FetchContent_Declare(
        audeo
        GIT_REPOSITORY https://github.com/NotAPenguin0/audeo.git
)

FetchContent_Declare(
        assimp
        GIT_REPOSITORY https://github.com/assimp/assimp.git
        GIT_TAG v6.0.6
        GIT_SHALLOW TRUE
)
# assimp builds itself with -Werror, so every new compiler warning (e.g.
# Apple Clang's -Wunsafe-buffer-usage) breaks our build. It's third-party
# code: don't let its warnings fail Omega. Its tests and tools aren't used.
set(ASSIMP_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ASSIMP_TOOLS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
        glfw
        GIT_REPOSITORY https://github.com/glfw/glfw.git
        GIT_TAG 3.3.8
)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
        glm
        GIT_REPOSITORY https://github.com/g-truc/glm.git
        GIT_TAG master
        GIT_SHALLOW TRUE
)
set(GLM_TEST_ENABLE OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
        libpng
        GIT_REPOSITORY https://github.com/glennrp/libpng.git
        GIT_TAG v1.6.43
)
FetchContent_Declare(
        spdlog
        GIT_REPOSITORY https://github.com/gabime/spdlog.git
        GIT_TAG v1.10.0
        GIT_SHALLOW TRUE
)
FetchContent_Declare(
        json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG v3.11.3
        GIT_SHALLOW TRUE
)

# GoogleTest — only pulled in when OMEGA_BUILD_TESTS is ON (default for the
# top-level build). Consumers that embed Omega via add_subdirectory can turn
# this off to skip the fetch.
option(OMEGA_BUILD_TESTS "Build Omega engine unit tests" ON)
if(OMEGA_BUILD_TESTS)
    FetchContent_Declare(
            googletest
            GIT_REPOSITORY https://github.com/google/googletest.git
            GIT_TAG v1.14.0
            GIT_SHALLOW TRUE
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
endif()

message(STATUS "${Green} GLFW Should Be Downloaded ${ColourReset}")
message(STATUS "${Green} GLM Should Be Downloaded ${ColourReset}")

FetchContent_MakeAvailable(reactphysics3d)
FetchContent_MakeAvailable(libzip)
FetchContent_MakeAvailable(audeo)
FetchContent_MakeAvailable(assimp)
FetchContent_MakeAvailable(glfw)
FetchContent_MakeAvailable(glm)
FetchContent_MakeAvailable(libpng)
FetchContent_MakeAvailable(spdlog)
FetchContent_MakeAvailable(json)
if(OMEGA_BUILD_TESTS)
    FetchContent_MakeAvailable(googletest)
    enable_testing()
    include(GoogleTest)
endif()


set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${PROJECT_SOURCE_DIR}/cmake")

add_subdirectory(Engine)
add_subdirectory(Demo)
if(OMEGA_BUILD_TESTS)
    add_subdirectory(Engine/tests)
endif()
