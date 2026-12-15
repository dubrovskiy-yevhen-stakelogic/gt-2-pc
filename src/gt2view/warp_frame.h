#pragma once
#include "gt2view/warp_math.h"
#include <vulkan/vulkan.h>
namespace gt2view::warp {
struct Target {
    VkExtent2D extent{};
    VkImage image[2]{};
    VkImageView view[2][2]{};
};
struct Frame {
    M4 rig{};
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
    int count=0, player=-1, skip=1, padding=0;
};
inline Mat narrow(const M4& m) {
    Mat r{};
    for(size_t i=0;i<16;++i) r[i]=float(m[i]);
    return r;
}
inline bool prepare(const Frame& cur,const Frame& prev,Uniform& u,PoseD& delta) {
    if(!prev.time || cur.time<=prev.time || cur.time-prev.time>65000000 || cur.scale!=prev.scale ||
       !deltaPose(prev.rig,cur.rig,cur.scale,delta) || translationMetres(delta)>9 || rotationDegrees(delta)>35) return false;
    for(int v=0;v<2;++v) {
        M4 inv{};
        if(!reprojection(cur.vp[v],cur.origin,prev.vp[v],prev.origin,u.world[v]) ||
           !invert(fromFloat(cur.vp[v]),inv)) return false;
        u.inverse[v]=narrow(inv);
        u.previous[v]=narrow(fromFloat(prev.vp[v]));
    }
    for(int i=0;i<16;++i) {
        if(!cur.car[i][15] || !prev.car[i][15]) continue;
        M4 a=cur.car[i], b=prev.car[i], inv{};
        for(int k=0;k<3;++k) { a[12+k]-=cur.origin[k]; b[12+k]-=prev.origin[k]; }
        if(!invert(a,inv)) continue;
        if(i==cur.local) u.player=u.count;
        u.actors[u.count++]={narrow(inv),narrow(b)};
    }
    u.skip=0;
    return true;
}
}
