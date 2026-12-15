#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aTexCoords;

out vec3 FragPos;
out vec3 Normal;
out vec2 TexCoords;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

// Portal clipping. When `enableClipping` is true, `clippingPlane` culls
// fragments whose world position lies on the wrong side of the plane.
//
// Engine encoding (see Portal::getClippingPlane and
// PortalTransformTest.ClippingPlaneEquationMatchesNormalAndPosition):
//   clippingPlane.xyz = -portalNormal
//   clippingPlane.w   =  dot(-portalNormal, portalPosition)
//   Plane equation:    dot(clippingPlane.xyz, X) - clippingPlane.w = 0
//
// For portal rendering the destination portal's plane is supplied. The
// portal camera sits on the `-portalNormal` side of that plane (i.e. the
// `+clippingPlane.xyz` side) and looks *through* the portal into the
// destination room on the `+portalNormal` side. We therefore want to
// **keep** fragments on the `+portalNormal` side and clip everything on
// the camera side (which would otherwise appear in front of the portal
// surface in the composited view). gl_ClipDistance[0] >= 0 keeps, so we
// write `clippingPlane.w - dot(FragPos, clippingPlane.xyz)` — equivalent
// to `dot(portalNormal, FragPos - portalPosition)`, positive on the
// destination-room side.
uniform vec4 clippingPlane;
uniform bool enableClipping;

void main()
{
    FragPos = vec3(model * vec4(aPos, 1.0));
    Normal = mat3(transpose(inverse(model))) * aNormal;
    TexCoords = aTexCoords;

    gl_Position = projection * view * vec4(FragPos, 1.0);

    if (enableClipping) {
        // Keep +portalNormal side (destination-room interior); clip
        // -portalNormal side (portal-camera side).
        gl_ClipDistance[0] = clippingPlane.w - dot(FragPos, clippingPlane.xyz);
    } else {
        // Positive => never clipped when the feature is off.
        gl_ClipDistance[0] = 1.0;
    }
}
