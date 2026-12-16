#version 330 core
// core.vs with linear blend skinning: each vertex follows up to four
// entries of the object's bone palette (see geometry/SkinnedModel.h).
// Pair it with core.fs.
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aTexCoords;
layout (location = 5) in ivec4 aBoneIds;
layout (location = 6) in vec4 aWeights;

out vec3 FragPos;
out vec3 Normal;
out vec2 TexCoords;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

const int MAX_BONES = 64;
uniform mat4 bones[MAX_BONES];

// Portal clipping; see core.vs for the plane's encoding.
uniform vec4 clippingPlane;
uniform bool enableClipping;

void main()
{
    mat4 skin = aWeights.x * bones[aBoneIds.x] +
                aWeights.y * bones[aBoneIds.y] +
                aWeights.z * bones[aBoneIds.z] +
                aWeights.w * bones[aBoneIds.w];
    mat4 world = model * skin;

    FragPos = vec3(world * vec4(aPos, 1.0));
    Normal = mat3(transpose(inverse(world))) * aNormal;
    TexCoords = aTexCoords;

    gl_Position = projection * view * vec4(FragPos, 1.0);

    if (enableClipping) {
        gl_ClipDistance[0] = clippingPlane.w - dot(FragPos, clippingPlane.xyz);
    } else {
        gl_ClipDistance[0] = 1.0;
    }
}
