#version 330 core
out vec4 FragColor;

// Surface coordinates: (0,0) bottom-left .. (1,1) top-right as seen from the
// portal's front.
in vec2 TexCoords;

uniform sampler2D portalTexture;

// How the portal picture is looked up:
//   Doorways and mirrors (useSurfaceUV = false) are windows. Their texture
//   is rendered with the player's own projection, so each fragment reads the
//   texel at its own screen position. `screenSize` is the current viewport
//   in framebuffer pixels (HiDPI-safe).
//   Screens (useSurfaceUV = true) show a remote camera's whole picture
//   mapped onto their face, like a monitor.
uniform vec2 screenSize;
uniform bool useSurfaceUV;

// Colour tint (Phase 1.5). intensity 0 = untouched, 1 = base * tint.
uniform bool  hasMirrorOverlay;
uniform float mirrorIntensity;
uniform vec3  mirrorTint;

// Image overlay, e.g. cracked or dirty glass, mapped onto the portal face.
// Its alpha times `overlayOpacity` sets how much it covers the picture.
uniform bool      hasOverlay;
uniform sampler2D overlayTexture;
uniform float     overlayOpacity;

// Stencil pipeline: the portal's picture is already on screen (drawn
// through a stencil mask), so only the overlay is drawn, alpha-blended —
// or, with tintOnly, the colour tint, multiplied in.
uniform bool overlayOnly;
uniform bool tintOnly;

void main()
{
    if (overlayOnly && tintOnly) {
        FragColor = vec4(mix(vec3(1.0), mirrorTint, mirrorIntensity), 1.0);
        return;
    }
    if (overlayOnly) {
        vec4 over = texture(overlayTexture, TexCoords);
        FragColor = vec4(over.rgb, clamp(over.a * overlayOpacity, 0.0, 1.0));
        return;
    }
    vec2 uv = useSurfaceUV ? TexCoords : gl_FragCoord.xy / screenSize;
    vec4 base = texture(portalTexture, uv);
    if (hasMirrorOverlay) {
        base.rgb = mix(base.rgb, base.rgb * mirrorTint, mirrorIntensity);
    }
    if (hasOverlay) {
        vec4 over = texture(overlayTexture, TexCoords);
        base.rgb = mix(base.rgb, over.rgb, clamp(over.a * overlayOpacity, 0.0, 1.0));
    }
    FragColor = vec4(base.rgb, 1.0);
}
