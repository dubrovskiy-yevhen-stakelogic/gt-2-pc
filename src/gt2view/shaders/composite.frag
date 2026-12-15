#version 450
#ifdef GT2_WEBGL
precision highp float;
precision highp int;
precision highp sampler2D;
#define GT2_VARYING(n)
#else
#define GT2_VARYING(n) layout(location = n)
#endif

// The composite pass of the edge-smoothing option: console-style FXAA (Rec.709 luma, the sub-pixel blend
// always on, an edge blend from a 5-step end-of-edge search at the 0.125 luma-gradient threshold), then AMD
// CAS sharpening when the scene target is upsampled, then the bloom add (the threshold glow of bloom.frag).
// Shared Vulkan/WebGL source: the Post block is push constants in Vulkan and plain uniforms in WebGL (the
// Push pattern of scene.frag).
#ifdef GT2_WEBGL
struct Post {
#else
layout(push_constant) uniform Post {
#endif
    vec2 texel;
    float fxaa;
    float sharpen;
    float bloomStrength;
    float dofStrength;
#ifdef GT2_WEBGL
};
uniform Post post;
#else
} post;
#endif

#ifdef GT2_WEBGL
uniform sampler2D sceneImage;
uniform sampler2D bloomImage;
#else
layout(set = 0, binding = 0) uniform sampler2D sceneImage;
layout(set = 0, binding = 1) uniform sampler2D bloomImage;
layout(set = 0, binding = 2) uniform sampler2D dofImage;
#endif

GT2_VARYING(0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

float Luma(vec3 rgb) { return dot(rgb, vec3(0.2126, 0.7152, 0.0722)); }

// FXAA 3.11's sub-pixel weight at full strength: the sub-pixel blend always contributes, and the edge blend
// adds on top of it when the edge search finds one.
const float kSubpixWeight = 1.0;

// The FXAA-filtered scene at uv (the raw texel when the blend is off). Both the final colour and the
// sharpening neighbourhood are read through here, so CAS sharpens the FXAA output.
vec3 SceneColour(vec2 uv) {
    if (post.fxaa <= 0.0) return texture(sceneImage, uv).rgb;
    vec2 t = post.texel;
    vec3 rgbM = texture(sceneImage, uv).rgb;
    float lumaM = Luma(rgbM);
    float lumaS = Luma(texture(sceneImage, uv + vec2(0.0, t.y)).rgb);
    float lumaE = Luma(texture(sceneImage, uv + vec2(t.x, 0.0)).rgb);
    float lumaN = Luma(texture(sceneImage, uv + vec2(0.0, -t.y)).rgb);
    float lumaW = Luma(texture(sceneImage, uv + vec2(-t.x, 0.0)).rgb);
    float rangeMax = max(max(lumaS, lumaM), max(lumaE, max(lumaN, lumaW)));
    float rangeMin = min(min(lumaS, lumaM), min(lumaE, min(lumaN, lumaW)));
    float range = rangeMax - rangeMin;
    if (range < max(0.0312, rangeMax * 0.125)) return rgbM; // flat: the exact texel
    float lumaNW = Luma(texture(sceneImage, uv + vec2(-t.x, -t.y)).rgb);
    float lumaSE = Luma(texture(sceneImage, uv + vec2(t.x, t.y)).rgb);
    float lumaNE = Luma(texture(sceneImage, uv + vec2(t.x, -t.y)).rgb);
    float lumaSW = Luma(texture(sceneImage, uv + vec2(-t.x, t.y)).rgb);
    float lumaNS = lumaN + lumaS;
    float lumaWE = lumaW + lumaE;
    float subpixNSWE = lumaNS + lumaWE;
    float edgeHorz1 = (-2.0 * lumaM) + lumaNS;
    float edgeVert1 = (-2.0 * lumaM) + lumaWE;
    float lumaNESE = lumaNE + lumaSE;
    float lumaNWNE = lumaNW + lumaNE;
    float edgeHorz2 = (-2.0 * lumaE) + lumaNESE;
    float edgeVert2 = (-2.0 * lumaN) + lumaNWNE;
    float lumaNWSW = lumaNW + lumaSW;
    float lumaSWSE = lumaSW + lumaSE;
    float edgeHorz4 = (abs(edgeHorz1) * 2.0) + abs(edgeHorz2);
    float edgeVert4 = (abs(edgeVert1) * 2.0) + abs(edgeVert2);
    float edgeHorz3 = (-2.0 * lumaW) + lumaNWSW;
    float edgeVert3 = (-2.0 * lumaS) + lumaSWSE;
    float edgeHorz = abs(edgeHorz3) + edgeHorz4;
    float edgeVert = abs(edgeVert3) + edgeVert4;
    float subpixNWSWNESE = lumaNWSW + lumaNESE;
    bool horzSpan = edgeHorz >= edgeVert; // the dominant edge direction of the 3x3 neighbourhood
    float subpixA = subpixNSWE * 2.0 + subpixNWSWNESE;
    // The sub-pixel estimate of the neighbourhood.
    float subpixB = (subpixA * (1.0 / 12.0)) - lumaM;
    float subpixC = clamp(abs(subpixB) / range, 0.0, 1.0);
    float subpixD = ((-2.0) * subpixC) + 3.0;
    float subpixE = subpixC * subpixC;
    float subpixF = subpixD * subpixE;
    float subpixG = subpixF * subpixF;
    float subpixH = subpixG * kSubpixWeight;
    // The higher-contrast side of the span carries the edge.
    float lumaSideN = horzSpan ? lumaN : lumaW;
    float lumaSideS = horzSpan ? lumaS : lumaE;
    float gradientN = lumaSideN - lumaM;
    float gradientS = lumaSideS - lumaM;
    float lumaNN = lumaSideN + lumaM;
    bool pairN = abs(gradientN) >= abs(gradientS);
    if (!pairN) lumaNN = lumaSideS + lumaM;
    float gradient = max(abs(gradientN), abs(gradientS));
    float gradientScaled = gradient * 1.0 / 4.0;
    // Walk the span from the half-texel step onto the edge until the edge ends (5 steps).
    vec2 spanStep = horzSpan ? vec2(t.x, 0.0) : vec2(0.0, t.y);
    vec2 perpStep = horzSpan ? vec2(0.0, t.y) : vec2(t.x, 0.0);
    float lengthSign = pairN ? -1.0 : 1.0;
    vec2 posB = uv + perpStep * (lengthSign * 0.5);
    vec2 posN = posB - spanStep;
    vec2 posP = posB + spanStep;
    float lumaEndN = Luma(texture(sceneImage, posN).rgb) - lumaNN * 0.5;
    float lumaEndP = Luma(texture(sceneImage, posP).rgb) - lumaNN * 0.5;
    float lumaMM = lumaM - lumaNN * 0.5;
    bool lumaMLTZero = lumaMM < 0.0;
    bool doneN = abs(lumaEndN) >= gradientScaled;
    bool doneP = abs(lumaEndP) >= gradientScaled;
    for (int i = 1; i < 5; ++i) { // the 5-step end-of-edge search
        if (doneN && doneP) break;
        if (!doneN) {
            posN -= spanStep;
            lumaEndN = Luma(texture(sceneImage, posN).rgb) - lumaNN * 0.5;
            doneN = abs(lumaEndN) >= gradientScaled;
        }
        if (!doneP) {
            posP += spanStep;
            lumaEndP = Luma(texture(sceneImage, posP).rgb) - lumaNN * 0.5;
            doneP = abs(lumaEndP) >= gradientScaled;
        }
    }
    // The edge ends give the sub-pixel shift across the edge; the sub-pixel estimate blends in always.
    float dstN = horzSpan ? uv.x - posN.x : uv.y - posN.y;
    float dstP = horzSpan ? posP.x - uv.x : posP.y - uv.y;
    bool goodSpanN = (lumaEndN < 0.0) != lumaMLTZero;
    bool goodSpanP = (lumaEndP < 0.0) != lumaMLTZero;
    float spanLength = dstP + dstN;
    float pixelOffset = (min(dstN, dstP) / -spanLength) + 0.5;
    bool goodSpan = dstN < dstP ? goodSpanN : goodSpanP;
    float pixelOffsetSubpix = max(goodSpan ? pixelOffset : 0.0, subpixH);
    return texture(sceneImage, uv + perpStep * (pixelOffsetSubpix * lengthSign)).rgb;
}

// AMD FidelityFX CAS, the 5-tap cross formulation; post.sharpen is AMD's sharpness (0..1).
vec3 Sharpen(vec2 uv) {
    vec2 t = post.texel;
    vec3 a = SceneColour(uv + vec2(0.0, -t.y));
    vec3 b = SceneColour(uv + vec2(-t.x, 0.0));
    vec3 c = SceneColour(uv);
    vec3 d = SceneColour(uv + vec2(t.x, 0.0));
    vec3 e = SceneColour(uv + vec2(0.0, t.y));
    vec3 mn = min(min(a, b), min(d, e));
    vec3 mx = max(max(a, b), max(d, e));
    mn += min(mn, c);
    mx += max(mx, c);
    vec3 amp = clamp(min(mn, 2.0 - mx) / max(mx, vec3(1e-6)), 0.0, 1.0);
    amp = sqrt(amp);
    float peak = 8.0 - 3.0 * post.sharpen; // AMD's mix(8, 5, sharpness)
    vec3 w = -amp / peak;
    return clamp((w * (a + b + d + e) + c) / (1.0 + 4.0 * w), 0.0, 1.0);
}

void main() {
    vec3 sceneColour = post.sharpen > 0.0 ? Sharpen(inUv) : SceneColour(inUv);
    // The depth of field mix runs on the sharp FXAA/CAS result, before the bloom add (bloom reads the sharp
    // scene). post.dofStrength is 0 when the option is off, which keeps the frame byte-identical.
#ifndef GT2_WEBGL
    if (post.dofStrength > 0.0) {
        vec4 dof = texture(dofImage, inUv);
        sceneColour = mix(sceneColour, dof.rgb, dof.a * post.dofStrength);
    }
#endif
    vec3 bloom = texture(bloomImage, inUv).rgb;
    // The bloom glow adds on top of the scene: post.bloomStrength is 0 when the option is off (the sampler
    // then binds the 1x1 black), which keeps the frame byte-identical to the effect being disabled.
    outColor = vec4(sceneColour + bloom * post.bloomStrength, 1.0);
}
