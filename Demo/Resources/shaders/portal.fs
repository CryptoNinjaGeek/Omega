#version 330 core
out vec4 FragColor;

in vec2 TexCoords;

uniform sampler2D portalTexture;

// The portal texture is rendered with the player's own projection, so a
// fragment on the portal surface reads the texel at its own screen position:
// the door then behaves like a window into the destination instead of a
// shrunken picture of it pasted onto the quad. `screenSize` is the current
// viewport size in pixels (framebuffer pixels, so HiDPI-safe).
uniform vec2 screenSize;

// Mirror overlay (Phase 1.5).
//
// When `hasMirrorOverlay` is true the sampled portal texture is tinted
// toward `mirrorTint` by `mirrorIntensity` ∈ [0, 1]:
//   intensity = 0  → exact destination view (no tint)
//   intensity = 1  → fully tinted (`base.rgb * mirrorTint`)
// `mirrorTint` defaults to (1, 1, 1) on the C++ side, which means even at
// intensity = 1 the result is unchanged unless the portal explicitly sets
// a coloured tint. Useful for sci-fi / cracked-glass mirrors.
uniform bool  hasMirrorOverlay;
uniform float mirrorIntensity;
uniform vec3  mirrorTint;

void main()
{
    vec4 base = texture(portalTexture, gl_FragCoord.xy / screenSize);
    if (hasMirrorOverlay) {
        base.rgb = mix(base.rgb, base.rgb * mirrorTint, mirrorIntensity);
    }
    FragColor = base;
}
