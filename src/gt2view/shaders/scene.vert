#version 450
#ifndef GT2_WEBGL
#extension GL_GOOGLE_include_directive : require
#endif
#ifdef GT2_WEBGL
precision highp float;
precision highp int;
precision highp sampler2D;
precision highp sampler2DArray;
#define GT2_VARYING(n)
#define noperspective
#else
#define GT2_VARYING(n) layout(location = n)
#endif

layout(location = 8) in float inCoverage;
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec2 inTexel;   // texel coordinates inside the texture page
layout(location = 2) in vec3 inColor;   // polygon colour / 255
layout(location = 3) in uint inPage;    // pageX | pageY << 16   (VRAM words)
layout(location = 4) in uint inClut;    // clutX | clutY << 16
layout(location = 5) in uint inFlags;   // 1 textured, 2 raw texture, 4 car (paint/brake aware), bits 8-9 colour depth
layout(location = 6) in vec4 inRect;    // UV rectangle of the vertex's triangle (min u, min v, max u, max v)

#ifdef GT2_WEBGL
struct Push {
#else
layout(push_constant) uniform Push {
#endif
    mat4 mvp;
    uint paint;
    uint brakeLit;
    uint stpPass;
    uint options; // 1 smooth textures, 2 affine mapping (scene items only; vk_scene_renderer.h RenderOptions)
    uint space;
    uint eye;
    int vertexBias; float farClip;
    vec4 hudClip;
    vec4 nativeModelRotation;
#ifdef GT2_WEBGL
};
uniform Push pc;
#else
} pc;
#endif

GT2_VARYING(19) out float outCoverage;
GT2_VARYING(0) out vec2 outTexel;
GT2_VARYING(1) out vec3 outColor;
GT2_VARYING(2) flat out uint outPage;
GT2_VARYING(3) flat out uint outClut;
GT2_VARYING(4) flat out uint outFlags;
// The same texel / colour interpolated linearly in screen space, like the PS1 GPU (the affine option).
GT2_VARYING(5) noperspective out vec2 outTexelAffine;
GT2_VARYING(6) noperspective out vec3 outColorAffine;
GT2_VARYING(7) flat out vec4 outRect;
GT2_VARYING(8) out vec3 outScreen;

GT2_VARYING(9) flat out uint outCache;
GT2_VARYING(10) out vec3 outPaintView;
#ifdef GT2_WEBGL
uniform highp usampler2D materialTable;
out float outAffineW;
uvec4 materialAt(uint i) { return texelFetch(materialTable, ivec2(int(i & 255u), int(i >> 8)), 0); }
#else
layout(std430, set = 0, binding = 4) readonly buffer MaterialTable { uvec4 entries[]; } materials;
uvec4 materialAt(uint i) { return materials.entries[i]; }
#endif
uint cachedPage() {
    if((inFlags & 64u)!=0u)return 0u;
    if ((inFlags & 1u) == 0u || (inFlags & (24u | 65536u | 131072u | 262144u)) != 0u) return 0u;
    uint clut = inClut;
    if ((inFlags & 4u) != 0u) {
        clut += pc.paint << 16;
        if ((clut & 65535u) == 224u && pc.brakeLit != 0u) clut += 16u;
    }
    uint key = clut | (((inFlags >> 8) & 3u) << 28);
    // kCourseSoft: painted-road texels are decoded into their own softened layer.
    if ((inFlags & 1073741824u) != 0u) key |= 1073741824u;
    // Must match DecodedTextureCache::Bucket, including the high CLUT row bits.
    uint at = (inPage * 73856093u) ^ (key * 19349663u);
    at ^= at >> 16;
    at *= 0x7feb352du;
    at = (at ^ (at >> 15)) & 4095u;
    for (uint i = 0u; i < 16u; ++i, at = (at + 1u) & 4095u) {
        uvec4 e = materialAt(at);
        if (e.w == 0u) break;
        if (e.x == inPage && e.y == key) return e.z;
    }
    return 0u;
}
#ifndef GT2_WEBGL
#define GT2_MONO_NATIVE
#include "native_model_vertex.glsl"
#endif
GT2_VARYING(20) flat out uint outCourseEye;
void main() {
    outCoverage=inCoverage;outCourseEye=0u;
    outCache = cachedPage();
    gl_Position = pc.mvp * vec4(inPos, 1.0);
    // Ordering-table tier (flags bits 12-13, 0 = none): reversed Z, so a larger clip z is nearer. The course's 2e-5
    // of the distance per tier (0.6 mm at 30 m) keeps coplanar decals above their surface and nothing else. A stock
    // car's menu/showroom near depth and the few millimetres between its windshield banner and the glass need a
    // larger step (kCarNear, shared with the HUD map bit, is set on the body and its reflection pass together).
    const uint tier = (inFlags >> 12) & 3u;
    const float tierStep = (inFlags & 524288u) != 0u ? 2e-3 : 2e-5;
    gl_Position.z *= 1.0 + float(tier) * tierStep;
    // A covered stock decal must not pull its shared body edges apart.
    if ((inFlags & (524288u | 33554432u | 16u | 64u)) == (524288u | 33554432u))
        gl_Position.z *= gl_Position.w / max(gl_Position.w - 0.025, 0.025);
    // Flat course decals (kCourseDecal, model-only bit 31) get a fixed extra offset over the asphalt. External
    // textures reuse that bit for their mirror mask, so they keep their normal depth.
    if ((inFlags & 2147483648u) != 0u && (inFlags & 16u) == 0u) gl_Position.z *= 1.0005;
    outTexel = inTexel;
    outColor = inColor;
    outPaintView=(inFlags & (16u|32768u))==(16u|32768u) ? inPos : vec3(0,0,-1);
#ifndef GT2_WEBGL
    outNativeAlpha=1.0;outNativeTint=vec3(1);outNativeMaterial=0u;outNativeInfo=vec4(0);outNativeState=vec4(0);outNativeEnvironmentBasis=mat3(1);
    if((inFlags & 64u)!=0u) {
        vec3 n=nativeVertices.entries[uint(gl_VertexIndex + pc.vertexBias)-GT2_NATIVE_MODEL_VERTEX_BASE].xyz;
        vec3 ray=nativeProjectedRay(inPos,pc.mvp);
        nativeVertex(nativeProjectedNormal(n,pc.mvp),-ray,ray,mat3(1),nativeModelBasis()*transpose(nativeProjectedBasis(pc.mvp)));
    } else
#endif
    if ((inFlags & 268435456u)!=0u) {
        mat3 basis=mat3(pc.mvp);
        // Remove projection/scale magnitude; only orientation drives the sheen.
        vec3 right=normalize(vec3(basis[0].x,basis[1].x,basis[2].x));
        vec3 down=normalize(vec3(basis[0].y,basis[1].y,basis[2].y));
        vec3 forward=normalize(cross(right,down));
#ifndef GT2_WEBGL
        if(pc.space==0u) {
            outColor=nativeModelBasis()*inColor;
            outPaintView=nativeModelBasis()*transpose(nativeProjectedBasis(pc.mvp))*nativeProjectedRay(inPos,pc.mvp);
        } else
#endif
        outColor=vec3(dot(right,inColor),-dot(down,inColor),-dot(forward,inColor));
    }
    #ifndef GT2_WEBGL
    if((pc.paint&0x10000000u)!=0u)outColor=courseHighlight(inPos,inColor,pc.mvp);
    #endif
    outPage = inPage;
    outClut = inClut;
    outFlags = inFlags;
    outTexelAffine = inTexel;
    outColorAffine = inColor;
#ifdef GT2_WEBGL
    // Reproduce noperspective interpolation in GLSL ES 3.00.
    outTexelAffine *= gl_Position.w;
    outColorAffine *= gl_Position.w;
    outAffineW = gl_Position.w;
    // Shared builders produce Vulkan clip coordinates (Y down, Z in [0,1]).
    gl_Position.y = -gl_Position.y;
    gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
#endif
    outRect = inRect;
    vec4 screen = pc.mvp * vec4(inPos, 1.0);
    outScreen = vec3(screen.xy, screen.w);
    if((pc.paint&0x00400000u)!=0u)gl_Position=vec4(inPos,1.);
    if ((pc.options & 0x80000000u) != 0u) outPaintView = inPos;
}
