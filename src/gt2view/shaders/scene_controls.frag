#version 450
#extension GL_GOOGLE_include_directive : require
layout(push_constant) uniform Push {
    mat4 mvp; uint paint; uint brakeLit; uint stpPass; uint options;
    uint space; uint eye; int vertexBias; float farClip; vec4 hudClip;
} pc;
layout(location=0) in vec2 inTexel;
layout(location=1) in vec3 inColor;
layout(location=2) flat in uint inPage;
layout(location=3) flat in uint inClut;
layout(location=4) flat in uint inFlags;
layout(location=5) noperspective in vec2 inTexelAffine;
layout(location=6) noperspective in vec3 inColorAffine;
layout(location=8) in vec3 inScreen;
layout(location=0) out vec4 outColor;
layout(set=0,binding=5) uniform sampler2D handAlbedo;
layout(std430,set=0,binding=1) readonly buffer External { uint texels[]; } ext;
layout(std430,set=0,binding=16) readonly buffer ExternalHigh { uint texels[]; } extHigh;
vec4 texel(ivec2 t,ivec2 size) {
    if((inFlags&8388608u)!=0u)t.x=clamp(t.x,0,size.x-1);
    if((inFlags&16777216u)!=0u)t.y=clamp(t.y,0,size.y-1);
    t=((t%size)+size)%size;
    uint at=inPage+uint(t.y)*uint(size.x)+uint(t.x);
    uint px=at<33554432u?ext.texels[at]:extHigh.texels[at-33554432u];
    return vec4(float(px&255u),float((px>>8)&255u),float((px>>16)&255u),float(px>>24))/255.;
}
void shadeControls() {
    if(pc.farClip>0. && inScreen.z>pc.farClip)discard;
    if(pc.stpPass==3u)discard;
    if((inFlags&65536u)!=0u){outColor=vec4(texture(handAlbedo,inTexel).rgb*inColor,1);return;}
    if(pc.hudClip.z>pc.hudClip.x && (any(lessThan(inScreen.xy/inScreen.z,pc.hudClip.xy)) || any(greaterThan(inScreen.xy/inScreen.z,pc.hudClip.zw))))discard;
    if((inFlags&1u)==0u){if(pc.stpPass==1u)discard;outColor=vec4((pc.options&2u)!=0u?inColorAffine:inColor,1);return;}
    vec2 uv=inTexel;
    if((pc.options&2u)!=0u)uv+=clamp(inTexelAffine-inTexel,vec2(-4),vec2(4));
    ivec2 size=ivec2(inClut&65535u,inClut>>16);
    vec4 c=texel(ivec2(floor(uv)),size);
    if(c.a<.5)discard;
    if((pc.options&1u)!=0u){
        vec2 p=uv-.5,f=fract(p);ivec2 lo=ivec2(floor(p));
        vec3 sum=vec3(0);float weight=0;
        for(int k=0;k<4;++k){ivec2 d=ivec2(k&1,k>>1);float w=(d.x==1?f.x:1.-f.x)*(d.y==1?f.y:1.-f.y);
            vec4 s=texel(lo+d,size);if(s.a<.5)continue;sum+=w*s.rgb;weight+=w;}
        if(weight>0.)c.rgb=sum/weight;
    }
    outColor=vec4(c.rgb*inColor,1);
}

#include "distance_fade.glsl"

void main() {
    shadeControls();
    outColor.rgb = applyDistanceFade(outColor.rgb, inScreen.z);
}
