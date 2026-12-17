// Distance fade toward the sky: scene geometry near the draw distance blends into the sky colour.
// Shared Vulkan/WebGL: the fade state is a UBO in Vulkan and plain uniforms in WebGL (the word()
// accessor pattern of scene.frag). Alpha is never touched.
#ifdef GT2_WEBGL
uniform vec4 fadeSky;
uniform vec4 fadeParams;
float fadeEnabled() { return fadeParams.x; }
vec4 fadeSkyColor() { return fadeSky; }
#else
layout(set = 0, binding = 17) uniform SceneFade { vec4 skyColor; vec4 params; mat4 lightModel; } sceneFade;

vec3 lightRoad(vec3 rgb, vec3 position) {
    mat4 m = sceneFade.lightModel;
    vec3 d = position - m[3].xyz;
    float z = -dot(d,normalize(m[2].xyz)) - 1.75;
    if (z <= 0. || z >= 62.) return rgb;
    float x = abs(dot(d,normalize(m[0].xyz)));
    float y = dot(d,normalize(m[1].xyz));
    float spread = 0.85 + 0.23*z;
    float beam = 1.-smoothstep(0.08,1.,abs(x-0.61-0.064*z)/spread);
    float spill = 1.-smoothstep(0.,1.,x/(1.6+z*.53));
    float cut = 1.-smoothstep(.48-.012*z,.76+.008*z,y);
    float power = (beam*.87+spill*.36)*cut*smoothstep(.1,4.5,z)*(1.-smoothstep(9.,62.,z));
    return rgb + (vec3(.085)+rgb*1.55)*vec3(1.,.92,.74)*power*clamp(1.-rgb,0.,1.);
}
float fadeEnabled() { return sceneFade.params.x; }
vec4 fadeSkyColor() { return sceneFade.skyColor; }
#endif

vec3 applyDistanceFade(vec3 rgb, float viewDepth) {
    // off, no draw distance, or a mirror pass: the exact former output
    if (fadeEnabled() < .5 || pc.farClip <= 0.0 || ((pc.options >> 6u) & 3u) != 0u) return rgb;
    return mix(rgb, fadeSkyColor().rgb, smoothstep(pc.farClip * 0.75, pc.farClip, viewDepth));
}
