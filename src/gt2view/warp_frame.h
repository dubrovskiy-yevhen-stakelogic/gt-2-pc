#pragma once
#include "gt2view/warp_math.h"
#include <vulkan/vulkan.h>
#include <cstddef>
namespace gt2view::warp {
struct Target {
    VkExtent2D extent{};
    VkImage image[2]{};
    VkImageView view[2][2]{};
};
struct Frame {
    M4 rig{};
    M4 wheel{}; // Camera-relative, like vp. Empty for vehicle-mounted controls.
    int camera=-1;
    float vp[2][16]{}, origin[3]{}, scale=1;
    std::array<M4,16> car{};
    int local=-1;
    int64_t time=0;
};
using Mat=std::array<float,16>;
struct Actor { Mat local, previous; };
struct Uniform {
    Mat world[2], inverse[2], previous[2];
    Actor actors[16];
    int count=0, player=-1, skip=1;
    float hudDepth=0;
    uint32_t bins[2][32][4]{};
    Mat wheel[2]{};
    alignas(16) int wheelActive[4]{};
};
static_assert(offsetof(Uniform,bins)%16==0);

// Project the same local bounds used by the exact per-pixel test. A box crossing
// the eye plane occupies every screen bin, but only the relevant depth bins.
inline void binActor(Uniform& u,int eye,int index,const M4& clip) {
    double lo[3]={1,1,1e30}, hi[3]={-1,-1,-1e30};
    for(int corner=0;corner<8;++corner) {
        const double x=corner&1?1.11:-1.11,y=corner&2?1.66:-.56,z=corner&4?2.56:-2.56;
        auto row=[&](int k){return clip[k]*x+clip[k+4]*y+clip[k+8]*z+clip[k+12];};
        const double w=row(3);
        lo[2]=std::min(lo[2],w);hi[2]=std::max(hi[2],w);
        for(int k=0;k<2 && w>0;++k) {
            const double v=row(k)/w;
            lo[k]=std::min(lo[k],v);hi[k]=std::max(hi[k],v);
        }
    }
    if(hi[2]<=0)return;
    if(lo[2]<=0){lo[0]=lo[1]=-1;hi[0]=hi[1]=1;}
    for(int k=0;k<3;++k) {
        auto bin=[k](double v){return int(std::clamp(k==2?v*.5:(v+1)*16.,0.,31.));};
        for(int j=bin(lo[k]-.001);j<=bin(hi[k]+.001);++j) u.bins[eye][j][k]|=1u<<index;
    }
};
inline Mat narrow(const M4& m) {
    Mat r{};
    for(size_t i=0;i<16;++i) r[i]=float(m[i]);
    return r;
}
inline bool prepare(const Frame& cur,const Frame& prev,Uniform& u,PoseD& delta) {
    // HudProjection places its head-locked plane two metres away.
    u.hudDepth=cur.scale>0 ? cur.vp[0][14]/(2*cur.scale) : 0;
    if(cur.camera!=prev.camera || !prev.time || cur.time<=prev.time || cur.time-prev.time>65000000 || cur.scale!=prev.scale ||
       !deltaPose(prev.rig,cur.rig,cur.scale,delta) || translationMetres(delta)>9 || rotationDegrees(delta)>35) return false;
    for(int v=0;v<2;++v) {
        M4 inv{};
        if(!reprojection(cur.vp[v],cur.origin,prev.vp[v],prev.origin,u.world[v]) ||
           !invert(fromFloat(cur.vp[v]),inv)) return false;
        u.inverse[v]=narrow(inv);
        u.previous[v]=narrow(fromFloat(prev.vp[v]));
        if(cur.wheel[15]) {
            u.wheelActive[0]=1;
            M4 local{};
            u.wheel[v]=narrow(identity());
            if(prev.wheel[15] && invert(cur.wheel,local))
                u.wheel[v]=narrow(mul(mul(fromFloat(prev.vp[v]),prev.wheel),mul(local,inv)));
        }
    }
    for(int i=0;i<16;++i) {
        if(!cur.car[i][15] || !prev.car[i][15]) continue;
        M4 a=cur.car[i], b=prev.car[i], inv{};
        for(int k=0;k<3;++k) { a[12+k]-=cur.origin[k]; b[12+k]-=prev.origin[k]; }
        if(!invert(a,inv)) continue;
        if(i==cur.local) u.player=u.count;
        for(int v=0;v<2;++v)binActor(u,v,u.count,mul(fromFloat(cur.vp[v]),a));
        u.actors[u.count++]={narrow(inv),narrow(b)};
    }
    u.skip=0;
    return true;
}
}
