cmake_minimum_required(VERSION 3.21)
project(oEngine)

set(CMAKE_CXX_STANDARD 20)

find_package(OpenGL REQUIRED)

# Fetch nlohmann/json
include(FetchContent)
FetchContent_Declare(
        json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG v3.11.2
)
FetchContent_MakeAvailable(json)

add_library(oEngine SHARED
        src/geometry/Quaternion.cpp
        src/geometry/Point2.cpp
        src/geometry/Point3.cpp
        src/geometry/Plane.cpp
        src/geometry/Matrix.cpp
        src/render/Window.cpp
        src/system/System.cpp
        src/system/Log.cpp
        include/system/Log.h
        src/render/Shader.cpp
        src/render/Texture.cpp
        src/render/Material.cpp
        src/render/PortalFramebuffer.cpp
        src/other/glad.c

        include/system/Global.h
        include/geometry/Quaternion.h
        include/geometry/Point2.h
        include/geometry/Point3.h
        include/geometry/Math.h
        include/geometry/Plane.h
        include/geometry/Matrix.h
        include/geometry/Point4.h
        include/geometry/Box.h
        include/geometry/Sphere.h
        include/geometry/BoxBase.h
        include/render/Window.h
        include/system/System.h
        include/render/KeyCodes.h

        include/render/Camera.h
        include/render/CameraFly.h
        include/render/CameraFPS.h
        include/render/PortalCamera.h
        include/render/ScriptedCapture.h

        include/render/Shader.h
        include/render/Texture.h
        include/geometry/Object.h
        src/geometry/Object.cpp
        include/utils/ObjectGenerator.h
        include/render/Material.h
        include/interface/Entity.h
        include/interface/Light.h
        include/render/DirectionalLight.h
        include/render/SpotLight.h
        include/render/PointLight.h
        src/render/PointLight.cpp
        include/render/LightAnimation.h
        src/render/LightAnimation.cpp
        include/render/LightSelection.h
        src/render/LightSelection.cpp
        src/render/DirectionalLight.cpp
        src/render/SpotLight.cpp
        include/system/FileSystem.h
        src/system/FileSystem.cpp
        include/system/ByteArray.h
        include/render/CubeTexture.h
        src/render/CubeTexture.cpp
        src/geometry/SkyBox.cpp
        include/geometry/SkyBox.h
        include/geometry/Scene.h
        include/geometry/Vertex.h

        src/utils/ObjectGenerator.cpp
        src/utils/Objects/Box.cpp
        src/utils/Objects/Dome.cpp
        src/utils/Objects/Mesh.cpp
        src/utils/Objects/Plane.cpp
        src/utils/Objects/Container.cpp
        src/geometry/Scene.cpp
        include/system/PhysicsObject.h

        src/render/Camera.cpp
        src/render/CameraFly.cpp
        src/render/CameraFPS.cpp
        src/render/PortalCamera.cpp
        src/render/ScriptedCapture.cpp
        src/render/PortalViewCamera.cpp
        src/render/Frustum.cpp

        src/geometry/ComplexObject.cpp
        include/geometry/ComplexObject.h

        src/system/TextureManager.cpp
        include/system/TextureManager.h

        src/utils/Loader.cpp
        src/utils/MeshShell.cpp
        src/utils/MeshShell.h
        include/utils/Loader.h

        include/geometry/ObjectTree.h
        src/geometry/ObjectTree.cpp
        include/geometry/Portal.h
        src/geometry/Portal.cpp
        include/geometry/PortalSurface.h
        src/geometry/PortalSurface.cpp
        include/geometry/PortalRenderer.h
        include/geometry/PlayerAvatar.h
        src/geometry/PortalRenderer.cpp
        src/geometry/PlayerAvatar.cpp
        include/geometry/SkinnedModel.h
        src/geometry/SkinnedModel.cpp
        include/utils/TwoBoneIK.h
        include/render/PortalFramebuffer.h
        include/utils/PortalSceneLoader.h
        src/utils/PortalSceneLoader.cpp

        include/world/Heightmap.h
        src/world/Heightmap.cpp
        include/world/TerrainMeshBuilder.h
        src/world/TerrainMeshBuilder.cpp
        include/world/TerrainCameraController.h
        src/world/TerrainCameraController.cpp
        include/world/Npc.h
        src/world/Npc.cpp
        include/world/PropColliders.h
        src/world/PropColliders.cpp
)

include_directories(oEngine PUBLIC include)

set(INCLUDE_DIRS
        ${OPENGL_INCLUDE_DIR}
        ${GLUT_INCLUDE_DIR}
)

target_link_libraries(oEngine
        ${OPENGL_LIBRARIES}
        ${GLUT_LIBRARIES}
        glm::glm
        glfw
        zip
        assimp
        reactphysics3d
        nlohmann_json::nlohmann_json
        spdlog::spdlog
)

target_compile_definitions(oEngine PRIVATE BUILD_ENGINE_LIB GL_SILENCE_DEPRECATION)
