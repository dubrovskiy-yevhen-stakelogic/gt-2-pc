// Fully cached draws. External, overlay and uncached materials use scene.frag.
layout(constant_id = 0) const bool cachedHud = false;
layout(constant_id = 1) const bool cachedWorld = false;
layout(push_constant) uniform Push {
    mat4 mvp; uint paint; uint brakeLit; uint stpPass; uint options;
    uint space; uint eye; int vertexBias; float farClip; vec4 hudClip;
} pc;
layout(location = 0) in vec2 inTexel;
layout(location = 1) in vec3 inColor;
layout(location = 2) flat in uint inPage;
layout(location = 3) flat in uint inClut;
layout(location = 4) flat in uint inFlags;
layout(location = 5) noperspective in vec2 inTexelAffine;
layout(location = 6) noperspective in vec3 inColorAffine;
layout(location = 7) flat in vec4 inRect;
layout(location = 8) in vec3 inScreen;
layout(location = 9) flat in uint inCache;
layout(location = 10) in vec3 inPaintView;
layout(set = 0, binding = 3) uniform sampler2DArray decodedPages;
layout(set = 0, binding = 5) uniform sampler2D handAlbedo;
layout(set = 0, binding = 6) uniform sampler2D rearView;
layout(set = 0, binding = 7) uniform sampler2D modelAtlas;
layout(location = 0) out vec4 outColor;
#include "texture_mips.glsl"
#include "paint_clearcoat.glsl"

vec3 cabinColor(vec3 color) {
    if ((inFlags & 536870912u)!=0u) return (inFlags & 67108864u)!=0u ? vec3(0,1,0) : vec3(.055,.060,.067);
    if ((inFlags & 67108864u)!=0u) return gl_FrontFacing ? vec3(1,0,1) : vec3(0,1,0);
    if (!gl_FrontFacing) {
        if ((inFlags & 134217728u)!=0u) return vec3(.055,.060,.067);
    }
    return color;
}

vec3 modelColor(vec3 base,vec3 color) {
    if ((inFlags & 268435456u)==0u) return cabinColor(base*color);
    if (!gl_FrontFacing) discard;
    return paintClearcoat(base,color,inPaintView,pc.space==0u,(inFlags & 32u)!=0u);
}

#include "authored_glass.glsl"

void shadeScene() {
    // Draw Distance: the same far clip in the main views, split screen and the rear-view mirror.
    if (pc.farClip > 0.0 && inScreen.z > pc.farClip) discard;
    if (!cachedWorld) {
    // Mirror-mask car glass samples the rear-view target. The mirror source pass
    // cannot sample itself, so draw those surfaces dark instead of the HUD image.
    if (((pc.options >> 6u) & 3u) >= 2u && (inFlags & 2097152u) != 0u) { outColor = vec4(.02, .025, .03, 1); return; }
    // Opaque and transparent draws share immutable geometry. Select fragments
    // before doing any texture reads, keeping early cabin depth effective.
    if (((pc.options >> 6u) & 3u) < 2u && ((inFlags & 32u)!=0u ? pc.stpPass!=3u : pc.stpPass==3u)) discard;
    if ((inFlags & 268435456u)!=0u && (inFlags & (16u|4194304u))==0u) {
        if (!gl_FrontFacing && ((pc.options >> 6u) & 3u) == 0u) discard;
#ifndef GT2_WEBGL
        outColor=vec4(stockPaintClearcoat(inColor,inPaintView,pc.space==0u || (pc.options & 16u)!=0u),1);return;
#endif
    }
    if ((inFlags & 4194304u) != 0u) {
        vec2 size=vec2(inClut & 65535u,inClut >> 16);
        vec2 origin=vec2(inPage & 65535u,inPage >> 16);
        vec2 uv=fract(inTexel/size)*size;
        if ((inFlags & 8388608u)!=0u) uv.x=clamp(inTexel.x,0.5,size.x-0.5);
        if ((inFlags & 16777216u)!=0u) uv.y=clamp(inTexel.y,0.5,size.y-0.5);
        // Same coverage rule as the general and imported-model shader paths.
        if ((pc.options & 1u)==0u || (inFlags & 1088u)==1088u) uv=floor(uv)+0.5;
        vec4 c=textureLod(modelAtlas,(origin+uv)/vec2(textureSize(modelAtlas,0)),0);
        if (((pc.options >> 6u) & 3u) >= 2u) c.a = 1.0;
        if ((inFlags & 2147483648u)!=0u) {
            if (c.a<0.5 && distance(c.rgb,vec3(8,16,16)/255.0)>.025) discard;
            c.a=1.0;
        }
        if ((inFlags & 2097152u)!=0u) {
            // The authored glass mask clips the reflected image to the mirror,
            // preserving its black border instead of filling the whole quad.
            if (c.a<0.5 && distance(c.rgb,vec3(8,16,16)/255.0)>.025) discard;
            outColor=vec4(textureLod(rearView,inColor.xy,0).rgb,1);return;
        }
        if ((inFlags & 32u)!=0u && c.a<.5/255.0) discard;
        if ((inFlags & (33554432u|32u))==0u && c.a<((inFlags & 1073741824u)!=0u ? .5/255.0 : .5)) discard;
        if(((pc.options >> 6u) & 3u) < 2u && authoredGlazing()){outColor=authoredGlass(c);return;}
        outColor=vec4(modelColor(c.rgb,inColor),(inFlags & 32u)!=0u?c.a:1.0);return;
    }
    if ((inFlags & 2097152u) != 0u) {
        outColor = vec4(textureLod(rearView, inTexel, 0).rgb, 1.0);
        return;
    }
    if ((inFlags & 65536u) != 0u) {
        outColor = vec4(texture(handAlbedo, inTexel).rgb * inColor, 1.0);
        return;
    }
    }
    if (cachedHud && pc.hudClip.z > pc.hudClip.x && (any(lessThan(inScreen.xy / inScreen.z, pc.hudClip.xy)) || any(greaterThan(inScreen.xy / inScreen.z, pc.hudClip.zw)))) discard;
    if ((inFlags & 2048u) != 0u) {
        if (((pc.options >> 6u) & 3u) == 1u || ((pc.options >> 6u) & 3u) == 3u) { if (gl_FrontFacing) discard; }
        else if (((pc.options >> 6u) & 3u) == 0u) { if (!gl_FrontFacing) discard; }
    }
    bool affine = (pc.options & 2u) != 0u;
    vec2 uv = affine ? inTexel + clamp(inTexelAffine - inTexel, vec2(-4), vec2(4)) : inTexel;
    vec3 color = affine ? inColorAffine : inColor;
    if ((inFlags & 1u) == 0u) {
        if (pc.stpPass == 1u) discard;
        outColor = vec4(cachedWorld ? color : cabinColor(color), 1); return;
    }
    if ((pc.options & 1u) != 0u && sampleMip(uv, color, outColor)) return;
    int layer = int((inCache & 65535u) - 1u);
    ivec2 nearest = clamp(ivec2(floor(uv)), ivec2(0), ivec2(255));
    if (cachedHud && (inFlags & 32768u) != 0u) nearest = clamp(nearest, ivec2(floor(inRect.xy)), ivec2(max(ceil(inRect.zw) - 1, floor(inRect.xy))));
    vec4 texel = texelFetch(decodedPages, ivec3(nearest, layer), 0);
    bool stp = (inCache & 65536u) != 0u;
    if ((inCache & 131072u) != 0u && texel.a == 0.0) {
        texel = texelFetch(decodedPages, ivec3(nearest, ++layer), 0); stp = true;
    }
    if (texel.a == 0.0 || (pc.stpPass == 1u && stp) || (pc.stpPass == 2u && !stp)) discard;
    vec3 rgb = floor(texel.rgb * 255.0 / 8.0) / 31.0;
    if ((pc.options & 1u) != 0u) {
        vec2 lo = clamp(floor(inRect.xy), vec2(0), vec2(255));
        vec2 hi = clamp(max(ceil(inRect.zw) - 1, lo), vec2(0), vec2(255));
        vec2 filteredUV = (clamp(uv - 0.5, lo, hi) + 0.5) / 256.0;
        vec4 filtered = textureLod(decodedPages, vec3(filteredUV, float(layer)), 0);
        if (filtered.a > 0) rgb = filtered.rgb / filtered.a;
    }
    if ((inFlags & 16384u) != 0u) {
        vec3 t5 = floor(texel.rgb * 255.0 / 8.0);
        rgb = min(floor(t5 * floor(color * 255.0 + 0.5) / 128.0), vec3(31)) / 31.0;
    } else if ((inFlags & 2u) == 0u) rgb = min(rgb * color * (255.0 / 128.0), vec3(1));
    outColor = vec4(rgb, 1);
}

#include "distance_fade.glsl"

void main() {
    shadeScene();
    // The mirror is a reflected camera, not a translucent material. Car coverage
    // alpha would otherwise make the body see-through in the mirror target.
    if (((pc.options >> 6u) & 3u) >= 2u) outColor.a = 1.0;
#ifndef GT2_WEBGL
    if ((pc.options & 0x80000000u) != 0u) outColor.rgb = lightRoad(outColor.rgb, inPaintView);
#endif
    outColor.rgb = applyDistanceFade(outColor.rgb, inScreen.z);
    // Apply diagnostic colour after all coverage tests, including rim alpha.
    if ((inFlags & 128u) != 0u) outColor.rgb = vec3(1,0,1);
}
