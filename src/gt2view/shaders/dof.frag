#version 450
// The depth of field pass (RenderOptions::depthOfField): half the scene resolution. For each pixel it decodes
// the scene depth (reversed Z, z_ndc = zNear / distance) to metres, computes the circle of confusion against the
// followed car's focus distance, and gathers a 12-tap Vogel disc scaled by it. A tap whose distance is nearer than
// the centre by more than kForegroundGate is skipped, so the sharp car never bleeds into the blurred background.
// The output alpha carries the CoC weight the composite mixes with. GT2_MS_DEPTH selects the sampler2DMS read of
// the multisampled scene depth (sample 0, like the MSAA variants of warp.frag).
layout(push_constant) uniform Dof {
    vec2 texel;   // 1 / half-res extent
    float focus;  // metres
    float zNear;
} dof;
layout(set = 0, binding = 0) uniform sampler2D sceneImage;
#ifdef GT2_MS_DEPTH
layout(set = 0, binding = 1) uniform sampler2DMS depthImage;
#else
layout(set = 0, binding = 1) uniform sampler2D depthImage;
#endif
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

const int kTaps = 12;
const float kMaxRadius = 6.0;       // half-res pixels
const float kNear = 0.40, kFar = 1.40, kForegroundGate = 0.25;

float DistanceAt(vec2 uv) {
#ifdef GT2_MS_DEPTH
    ivec2 size = textureSize(depthImage);
    float z = texelFetch(depthImage, clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1), 0).r;
#else
    float z = texture(depthImage, uv).r;
#endif
    // The scene pass draws world geometry through depth band 0 of the viewport (VkViewport depth range
    // [0, 0.5], see DepthBand in the renderer), so the stored depth is half the clip z (zNear / distance).
    return 0.5 * dof.zNear / max(z, 1e-6);
}

// 0 inside the focus band, 1 at the far field; the band is relative to the focus distance, so a chase camera
// (focus ~8 m) and a trackside replay (focus ~40 m) both keep the car's own depth span inside it.
float CircleOfConfusion(float metres) {
    return smoothstep(kNear, kFar, abs(metres - dof.focus) / max(dof.focus, 0.5));
}

void main() {
    float centre = DistanceAt(inUv);
    float coc = CircleOfConfusion(centre);
    vec3 colour = texture(sceneImage, inUv).rgb;
    if (coc > 0.0) {
        float radius = kMaxRadius * coc;
        vec3 sum = colour;
        float weight = 1.0;
        for (int i = 0; i < kTaps; ++i) {
            float angle = float(i) * 2.39996323;              // golden angle, Vogel disc
            vec2 offset = vec2(cos(angle), sin(angle)) * sqrt((float(i) + 0.5) / float(kTaps)) * radius * dof.texel;
            float tap = DistanceAt(inUv + offset);
            float keep = tap >= centre * (1.0 - kForegroundGate) ? 1.0 : 0.0;
            sum += texture(sceneImage, inUv + offset).rgb * keep;
            weight += keep;
        }
        colour = sum / weight;
    }
    outColor = vec4(colour, coc);
}
