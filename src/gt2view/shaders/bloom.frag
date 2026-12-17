#version 450
#ifdef GT2_WEBGL
precision highp float;
precision highp int;
precision highp sampler2D;
#define GT2_VARYING(n)
#else
#define GT2_VARYING(n) layout(location = n)
#endif

// The bloom chain feeding the composite pass: mode 0 is the bright-pass + downsample (the scene colour onto
// the half-res grid through the luma knee), mode 1 the horizontal 9-tap Gaussian of that result and mode 2
// the vertical pass into the image the composite's bloom sampler reads. Shared Vulkan/WebGL source: the
// BloomPass block is push constants in Vulkan and plain uniforms in WebGL (the Post pattern of composite.frag).
#ifdef GT2_WEBGL
struct BloomPass {
#else
layout(push_constant) uniform BloomPass {
#endif
    vec2 texel;
    float mode;
    float threshold;
#ifdef GT2_WEBGL
};
uniform BloomPass bloomPass;
#else
} bloomPass;
#endif

#ifdef GT2_WEBGL
uniform sampler2D sceneImage;
uniform sampler2D bloomImage;
#else
layout(set = 0, binding = 0) uniform sampler2D sceneImage;
layout(set = 0, binding = 1) uniform sampler2D bloomImage;
#endif

GT2_VARYING(0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

float Luma(vec3 rgb) { return dot(rgb, vec3(0.2126, 0.7152, 0.0722)); }

// The bright-pass soft knee's half-width: luma below threshold - knee contributes nothing, so dim scenes
// never bloom (the threshold of the pass is pushed; the knee is fixed).
const float kKnee = 0.10;

// The 9-tap separable Gaussian at sigma ~= 1.5 texels of the half-res grid (offsets 0..4, normalized to 1
// so the blur never brightens its source).
const float kWeights[5] = float[](0.266560, 0.213445, 0.109586, 0.036075, 0.007615);

void main() {
    if (bloomPass.mode < 0.5) {
        // Mode 0: bright-pass + downsample. The half-res grid samples the scene colour (the linear filter
        // averages the covered texels at the grid centres), the knee writes exact zero below the cutoff,
        // and the colour is premultiplied by the knee contribution so the glow keeps the hue of its source
        // and can never exceed it in luma.
        vec3 rgb = texture(sceneImage, inUv).rgb;
        float luma = Luma(rgb);
        float knee = max(luma - (bloomPass.threshold - kKnee), 0.0);
        outColor = vec4(rgb * (knee / max(luma, 1e-4)), 1.0);
        return;
    }
    // Modes 1 and 2: the separable blur, one axis per draw (mode 1 horizontal, mode 2 vertical).
    vec2 blurStep = bloomPass.mode < 1.5 ? vec2(bloomPass.texel.x, 0.0) : vec2(0.0, bloomPass.texel.y);
    vec3 sum = texture(bloomImage, inUv).rgb * kWeights[0];
    for (int i = 1; i < 5; ++i) {
        sum += texture(bloomImage, inUv + blurStep * float(i)).rgb * kWeights[i];
        sum += texture(bloomImage, inUv - blurStep * float(i)).rgb * kWeights[i];
    }
    outColor = vec4(sum, 1.0);
}
