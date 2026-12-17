#version 450
#extension GL_GOOGLE_include_directive : require
// Imported GT4 course contract only. Preserve GS alpha/fog and atlas filtering
// without the car, UI, VRAM, room or hand paths of the general scene shader.
layout(std430,set=0,binding=1) readonly buffer External {uint texels[];} ext;
uint externalWord(uint i){return ext.texels[i];}
layout(set=0,binding=14) uniform sampler2D generatedAtlas;
layout(set=0,binding=15) uniform sampler2DArray courseGlare;
layout(set=0,binding=13) uniform NativeEnvironmentViews {mat4 camera[3];vec4 enabled;vec4 lightDirection;vec4 lightAmbient;vec4 lightDiffuse;vec4 lightSpecular;vec4 stockSky;vec4 courseLight;vec4 courseSpecular;vec4 courseGlare;} nativeViews;
layout(push_constant) uniform Push {mat4 mvp;uint paint;uint brakeLit;uint stpPass;uint options;uint space;uint eye;int vertexBias; float farClip;vec4 hudClip;vec4 nativeModelRotation;} pc;
#include "distance_fade.glsl"
layout(location=10) in vec3 inPaintView;
layout(location=0) in vec2 inTexel;
layout(location=1) in vec3 inColor;
layout(location=2) flat in uint inPage;
layout(location=3) flat in uint inClut;
layout(location=4) flat in uint inFlags;
layout(location=5) noperspective in vec2 inTexelAffine;
layout(location=6) noperspective in vec3 inColorAffine;
layout(location=8) in vec3 inScreen;
layout(location=19) in float inCoverage;
layout(location=20) flat in uint inCourseEye;
layout(location=0) out vec4 outColor;
layout(constant_id=4) const uint coursePass=0u;
layout(constant_id=5) const uint blurCount=0xffffffffu;
layout(constant_id=6) const bool leanCourse=false;
vec4 generatedLevel(uint base,ivec2 size,vec2 uv,int level) {
    uint packed=externalWord(base+((inFlags&128u)!=0u?0u:uint(size.x*size.y))+uint(level));
    vec2 origin=vec2(packed&65535u,packed>>16);
    ivec2 dims=max(size>>level,ivec2(1));
    vec2 at=clamp(uv*vec2(dims),vec2(.5),vec2(dims)-.5);
    return textureLod(generatedAtlas,(origin+at)/4096.,0.);
}
vec2 courseCoord(vec2 uv){
    if((inFlags&8388608u)==0u)uv.x=fract(uv.x);
    if((inFlags&16777216u)==0u)uv.y=fract(uv.y);
    return uv;
}
vec4 generatedSample(uint base,ivec2 size,vec2 uv,float lod) {
    float last=floor(log2(float(max(size.x,size.y))));
    lod=clamp(lod,0.,last);int level=int(lod);
    vec4 c=mix(generatedLevel(base,size,uv,level),generatedLevel(base,size,uv,min(level+1,int(last))),fract(lod));
    if(c.a>1e-5)c.rgb/=c.a;
    return c;
}
void shadeCourse(){
    if(coursePass==0u ? (pc.paint&0x00400000u)!=0u : coursePass>=2u) {
        outColor=vec4(0);
        if(coursePass==0u ? (pc.paint&0x00800000u)!=0u : coursePass==3u) {
            uint setup=uint(nativeViews.courseGlare.w);int n=int(blurCount==0xffffffffu ? (setup>>20)&15u : blurCount);
            vec2 size=vec2(textureSize(courseGlare,0).xy);vec3 light=vec3(0);
            // CORE 003411d0 repeats bilinear copies shifted by half a texel.
            // Their separable convolution is the binomial kernel (no Gaussian guess).
            vec2 uv=n==0?inTexel:inTexel*(size-vec2(float(n)-.5))/size;
            if(n==4) {
                // Fold the bilinear phase into [1 4 6 4 1], then let each
                // hardware fetch interpolate a pair of adjacent coefficients.
                vec2 texel=uv*size-.5;
                vec2 t=fract(texel),origin=floor(texel)+.5;
                vec2 w[3]=vec2[3](5.-4.*t,vec2(10.),1.+4.*t);
                vec2 at[3]=vec2[3]((origin+(4.-3.*t)/w[0])/size,
                                   (origin+2.+(4.+2.*t)/w[1])/size,
                                   (origin+4.+t/w[2])/size);
                for(int y=0;y<3;++y)for(int x=0;x<3;++x)
                    light+=textureLod(courseGlare,vec3(at[x].x,at[y].y,float(inCourseEye)),0.).rgb*w[x].x*w[y].y;
                light*=1./256.;
            } else {
            float wy=exp2(-float(n));
            for(int y=0;y<=n;++y) {
                float wx=exp2(-float(n));
                for(int x=0;x<=n;++x) {
                    light+=texture(courseGlare,vec3(uv+vec2(x,y)/size,float(inCourseEye))).rgb*wx*wy;
                    wx*=float(n-x)/float(x+1);
                }
                wy*=float(n-y)/float(y+1);
            }
            }
            outColor=vec4(light*nativeViews.courseGlare.rgb*uintBitsToFloat(pc.brakeLit),0);
        }
        return;
    }

 if((inFlags&32u)!=0u ? pc.stpPass!=3u : pc.stpPass==3u)discard;
 if(!leanCourse && pc.hudClip.z>pc.hudClip.x && (any(lessThan(inScreen.xy/inScreen.z,pc.hudClip.xy)) || any(greaterThan(inScreen.xy/inScreen.z,pc.hudClip.zw))))discard;
 if(pc.farClip>0. && 1./max(gl_FragCoord.w,1e-8)>pc.farClip)discard;
 if((inFlags&2048u)!=0u && !gl_FrontFacing)discard;
 bool smoothTextures=leanCourse || (pc.options&1u)!=0u;
 vec2 uv=inTexel;
 vec3 color=inColor;
 if(!leanCourse && (pc.options&2u)!=0u){uv+=clamp(inTexelAffine-inTexel,vec2(-4),vec2(4));color=inColorAffine;}
 if((inFlags&1u)==0u){if(pc.stpPass==1u)discard;outColor=vec4(color,clamp(inCoverage,0.,1.));return;}
 ivec2 size=ivec2(inClut&65535u,inClut>>16);
 vec2 dx=dFdx(uv),dy=dFdy(uv);
 float sx=dot(dx,dx),sy=dot(dy,dy);
 float major=max(sx,sy),minor=max(1.,min(sx,sy));
 vec2 coord=(smoothTextures?uv:floor(uv)+.5)/vec2(size);
 vec4 c;
 // At grazing angles the long footprint along the road should not blur across it.
 if(smoothTextures && pc.space==0u && major>4.*minor) {
     vec2 offset=.25*(sx>sy?dx:dy)/vec2(size);
     float lod=.5*log2(major)-1.;
     vec4 a=generatedSample(inPage,size,courseCoord(coord-offset),lod);
     vec4 b=generatedSample(inPage,size,courseCoord(coord+offset),lod);
     c=vec4((a.rgb*a.a+b.rgb*b.a)/max(a.a+b.a,1e-5),.5*(a.a+b.a));
 } else {
     float lod=smoothTextures?.5*log2(max(1.,major)):0.;
     c=generatedSample(inPage,size,courseCoord(coord),lod);
 }
 c.a*=inCoverage;
 float a=c.a*128.,ref=float((pc.paint>>4)&255u);int f=int(pc.paint&15u)-1;
 bool pass=f<0||f==1||(f==2&&a<ref)||(f==3&&a<=ref)||(f==4&&abs(a-ref)<.5)||(f==5&&a>=ref)||(f==6&&a>ref)||(f==7&&abs(a-ref)>=.5);
 if(pass==((pc.paint&0x20000000u)!=0u))discard;
 outColor=vec4(c.rgb*inColor,clamp(c.a,0.,1.));
}
void main(){shadeCourse();
    if((pc.paint&0xc0000000u)==0xc0000000u) {
        float distance=1./max(gl_FragCoord.w,1e-8);
        float amount=float((pc.paint>>12)&255u);
        float f=clamp(floor((255.-amount)*min(distance,pc.nativeModelRotation.w)/distance+amount+.1),0.,255.);
        float gain=uintBitsToFloat(pc.brakeLit);
        outColor.rgb=((f*min(outColor.rgb/max(gain,1e-5),vec3(1))+(255.-f)*pc.nativeModelRotation.rgb)/256.)*gain;
    }

    if ((pc.options & 0x80000000u) != 0u) outColor.rgb = lightRoad(outColor.rgb, inPaintView);
}
