#include "gt2view/course_faces.h"
#include "gt2view/course_cutout_rate.h"
#include "gt2view/scene_types.h"
#include <stdexcept>
#include <iostream>
#include <cmath>
int main(){
    using gt2view::CourseCutoutFullRate;
    const auto check=[](bool value){if(!value)throw std::runtime_error("course cutout rate");};
    struct Point { std::array<float,3> position; };
    const Point points[]={{{0,0,0}},{{0,1,0}},{{1,1,0}},{{1,1,.001f}},{{0,0,0}}};
    const std::vector<Point> vertices(std::begin(points),std::end(points));
    check(gt2view::PairedCourseFaces(vertices,{0,1,2,1,4,2,0,3,1,0,0,1}) ==
          std::vector<bool>({true,true,false,false}));
    check(gt2view::PairedCourseFaces(vertices,{0,1,2,1,2,0}) == std::vector<bool>({false,false}));
    check(CourseCutoutFullRate(0,255,1,1,6,32)); // fence/crowd mask
    check(CourseCutoutFullRate(0,255,1,1,6,127));
    check(CourseCutoutFullRate(0,255,1,1,4,32)); // equality inside interval
    check(CourseCutoutFullRate(0,255,1,1,7,32));
    check(!CourseCutoutFullRate(255,255,1,1,6,32)); // opaque asphalt
    check(!CourseCutoutFullRate(128,255,1,1,6,32)); // varying alpha, no cutout
    check(!CourseCutoutFullRate(0,255,1,1,1,32)); // alpha test disabled
    check(!CourseCutoutFullRate(0,255,1,1,0,32));
    check(!CourseCutoutFullRate(0,255,1,1,6,255));
    check(CourseCutoutFullRate(128,255,0,1,6,32)); // vertex coverage crosses test
    using gt2view::CourseAlphaPassInvisible;
    check(CourseAlphaPassInvisible(255,255,0,0,6,32,false));
    check(!CourseAlphaPassInvisible(255,255,0,0,6,32,true));
    check(!CourseAlphaPassInvisible(255,255,0,1,6,32,false));
    check(CourseAlphaPassInvisible(255,255,1,1,6,127,true)); // opaque texture: fail pass cannot draw
    check(!CourseAlphaPassInvisible(0,255,1,1,6,127,true)); // crowds retain both passes
    check(!CourseAlphaPassInvisible(255,255,127.f/128,127.f/128,6,127,false)); // boundary remains conservative
    for(int f=-1;f<8;++f)for(int ref:{0,32,127,255})for(unsigned lo:{0u,64u,128u,255u})for(unsigned hi:{0u,64u,128u,255u}) {
        if(hi<lo)continue;
        for(bool fail:{false,true})if(CourseAlphaPassInvisible(lo,hi,.5f,1.f,f,ref,fail))
            for(unsigned texel=lo;texel<=hi;++texel)for(float coverage:{.5f,.75f,1.f}) {
                const float a=texel*(128.f/255.f)*coverage;
                const bool pass=f<0 || f==1 || (f==2 && a<ref) || (f==3 && a<=ref) ||
                    (f==4 && std::abs(a-ref)<.5f) || (f==5 && a>=ref) || (f==6 && a>ref) || (f==7 && std::abs(a-ref)>=.5f);
                check(pass==fail);
            }
    }
    gt2view::DrawItem base,other;base.courseState=0x80000007u;other=base;
    other.firstVertex=300;other.vertexCount=90;check(gt2view::SameCourseDrawState(base,other,true));
    other.softParticle=2;check(!gt2view::SameCourseDrawState(base,other,true));check(gt2view::SameCourseDrawState(base,other,false));
    const auto separate=[&](auto change){auto modified=base;change(modified);check(!gt2view::SameCourseDrawState(base,modified,false));};
    separate([](auto& d){d.mvp[0]=1;});separate([](auto& d){d.space=gt2view::kSpaceWorld;});
    separate([](auto& d){d.headlightReceiver=1;});
    separate([](auto& d){d.paint=1;});separate([](auto& d){d.brakeLit=1;});
    separate([](auto& d){d.blend=gt2view::kBlendAlpha;});separate([](auto& d){d.stpPass=3;});
    separate([](auto& d){d.scissor[2]=1;});separate([](auto& d){d.clearDepth=1;});
    separate([](auto& d){d.cabinDepth=1;});separate([](auto& d){d.nativeModelRotation[0]=1;});
    separate([](auto& d){d.courseState^=16;});separate([](auto& d){d.courseGain=2;});
    std::cout<<"Course cutout shading-rate checks passed\n";
}
