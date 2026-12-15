#version 330 core

// Terrain vertex shader for Phase 1 MVP. Matches the 5-attribute vertex layout
// used by the rest of the engine (see Engine/include/geometry/Vertex.h and
// Engine/src/utils/Objects/Mesh.cpp) so terrain meshes flow through the same
// Object/Scene pipeline as any other mesh:
//   0 = position, 1 = normal, 2 = uv, 3 = tangent, 4 = bitangent.
//
// Responsibilities: forward world-space position, normal, and tiled UV to the
// fragment shader; compute gl_Position; honor the portal clipping plane so
// terrain chunks don't bleed into portal sub-views.

layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aTexCoords;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

// Same portal clipping uniforms as core.vs — keeping them here means the
// terrain shader plugs into the existing portal rendering path without
// Scene::render having to know it's drawing a different material.
uniform vec4 clippingPlane;
uniform bool enableClipping;

out vec3 FragPos;
out vec3 Normal;
out vec2 TexCoords;
// World-space height passed separately — the splat shader keys on world Y
// directly rather than reconstructing it from FragPos so heightmap transforms
// that move the terrain around don't require re-tuning the band thresholds.
out float WorldHeight;

void main() {
    vec4 worldPos = model * vec4(aPos, 1.0);
    FragPos = vec3(worldPos);
    WorldHeight = FragPos.y;
    Normal = mat3(transpose(inverse(model))) * aNormal;
    TexCoords = aTexCoords;
    gl_Position = projection * view * worldPos;

    if (enableClipping) {
        gl_ClipDistance[0] = clippingPlane.w - dot(FragPos, clippingPlane.xyz);
    } else {
        gl_ClipDistance[0] = 1.0;
    }
}
