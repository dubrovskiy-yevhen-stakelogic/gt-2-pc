#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 motion;
layout(push_constant) uniform Eye {int eye;} pc;
#ifdef WARP_MS
layout(binding=0) uniform sampler2DMSArray depthMap;
#else
layout(binding=0) uniform sampler2DArray depthMap;
#endif
struct Actor { mat4 local; mat4 previous; };
layout(std140,binding=1) uniform Data {
    mat4 world[2], inv[2], previous[2];
    Actor actors[16];
    int count, player, skip, padding;
} u;
void main() {
    int v=pc.eye;
#ifdef WARP_MS
    ivec2 size=textureSize(depthMap).xy;
#else
    ivec2 size=textureSize(depthMap,0).xy;
#endif
    float raw=texelFetch(depthMap,ivec3(ivec2(uv*size),v),0).x;
    // Undo the renderer's reversed-Z viewport bands.
    float d=raw<.5 ? raw*2. : raw<.75 ? (raw-.5)*4. : raw<.875 ? (raw-.75)*8. : 0.;
    gl_FragDepth=1.-d;
    motion=vec4(0.);
    if(u.skip!=0 || raw>=.875) return;
    vec4 p=vec4(uv*2.-1.,d,1.);
    vec4 prev=u.world[v]*p;
    if(d>0.) {
        vec4 point=u.inv[v]*p;
        for(int i=0;i<u.count;++i) {
            if(raw>=.5 && i!=u.player) continue;
            vec4 local=u.actors[i].local*point;
            if(raw<.5 && any(greaterThan(abs(local.xyz-vec3(0,.55,0)*local.w),vec3(1.1,1.1,2.55)*local.w))) continue;
            prev=u.previous[v]*u.actors[i].previous*local;
            break;
        }
    }
    if(prev.w>1e-5) {
        vec3 delta=p.xyz-prev.xyz/prev.w;
        motion=vec4(clamp(delta*vec3(1,-1,-1),-2.,2.),0.);
    }
}
