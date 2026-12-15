// Distance fade toward the sky: scene geometry near the draw distance blends into the sky colour.
// Shared Vulkan/WebGL: the fade state is a UBO in Vulkan and plain uniforms in WebGL (the word()
// accessor pattern of scene.frag). Alpha is never touched.
#ifdef GT2_WEBGL
uniform vec4 fadeSky;
uniform vec4 fadeParams;
float fadeEnabled() { return fadeParams.x; }
vec4 fadeSkyColor() { return fadeSky; }
#else
layout(set = 0, binding = 17) uniform SceneFade { vec4 skyColor; vec4 params; } sceneFade;
float fadeEnabled() { return sceneFade.params.x; }
vec4 fadeSkyColor() { return sceneFade.skyColor; }
#endif

vec3 applyDistanceFade(vec3 rgb, float viewDepth) {
    // off, no draw distance, or a mirror pass: the exact former output
    if (fadeEnabled() < .5 || pc.farClip <= 0.0 || ((pc.options >> 6u) & 3u) != 0u) return rgb;
    return mix(rgb, fadeSkyColor().rgb, smoothstep(pc.farClip * 0.75, pc.farClip, viewDepth));
}
