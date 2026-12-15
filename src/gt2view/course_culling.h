#pragma once
#include <array>
namespace gt2view {
// Conservative AABB support against Vulkan clip planes. Used by mono, mirrors,
// environment capture, and independently for each eye of the stereo union.
inline bool CourseBoundsOutside(const std::array<float,3>& lo,const std::array<float,3>& hi,const float* clip,
                                float xmin=-1,float xmax=1,float ymin=-1,float ymax=1) {
    for(int plane=0;plane<6;++plane) {
        const int axis=plane/2;const float sign=plane%2?-1.f:1.f;
        const float bound=axis==0?(plane%2?xmax:-xmin):axis==1?(plane%2?ymax:-ymin):(plane%2?1.f:0.f);
        float maximum=bound*clip[15]+sign*clip[12+axis];
        for(int k=0;k<3;++k){const float c=bound*clip[k*4+3]+sign*clip[k*4+axis];maximum+=c*(c>=0?hi[k]:lo[k]);}
        if(maximum < -0.001f)return true;
    }
    return false;
}
}
