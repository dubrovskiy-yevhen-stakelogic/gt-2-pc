#pragma once
#include <algorithm>
namespace gt2view {
// A coarse fragment can cover four screen pixels. Keep texture alpha-test
// transitions at full rate: fences/crowds must not jump in 2x2 pixel blocks.
inline bool CourseCutoutFullRate(unsigned alphaMin,unsigned alphaMax,float coverageMin,float coverageMax,int function,int reference) {
    if(function<2 || function>7 || alphaMin==alphaMax)return false;
    const float lo=float(alphaMin)*(128.f/255.f)*std::max(coverageMin,0.f);
    const float hi=float(alphaMax)*(128.f/255.f)*std::max(coverageMax,0.f);
    return float(reference)>=lo-.5f && float(reference)<=hi+.5f;
}
// Conservative alpha interval of every texel, mip and interpolated vertex.
// Only discard a whole imported pass when the fragment test cannot contribute.
inline bool CourseAlphaPassInvisible(unsigned alphaMin,unsigned alphaMax,float coverageMin,float coverageMax,int function,int reference,bool failure) {
    const float lo=float(alphaMin)*(128.f/255.f)*std::max(coverageMin,0.f)-.001f;
    const float hi=float(alphaMax)*(128.f/255.f)*std::max(coverageMax,0.f)+.001f;
    bool always=function<0 || function==1,never=function==0;
    if(function==2){always=hi<reference;never=lo>=reference;}
    if(function==3){always=hi<=reference;never=lo>reference;}
    if(function==4){always=lo>reference-.5f && hi<reference+.5f;never=hi<=reference-.5f || lo>=reference+.5f;}
    if(function==5){always=lo>=reference;never=hi<reference;}
    if(function==6){always=lo>reference;never=hi<=reference;}
    if(function==7){always=hi<=reference-.5f || lo>=reference+.5f;never=lo>reference-.5f && hi<reference+.5f;}
    return failure?always:never;
}

}
