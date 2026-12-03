#include "offscreen_car_audit.h"
#include <iostream>
#include <cstdlib>
using namespace gt2view;
static void Reference(bool enabled) {
#ifdef _WIN32
    _putenv_s("GT2_AUDIT_GENERAL_CACHED_WORLD",enabled?"1":"");
#else
    if(enabled)setenv("GT2_AUDIT_GENERAL_CACHED_WORLD","1",1);else unsetenv("GT2_AUDIT_GENERAL_CACHED_WORLD");
#endif
}
int main(){try{
    Device device;VkContext context(device.existing);
    VkSceneRenderer renderer(context,{256,256},VK_FORMAT_R8G8B8A8_UNORM);
    renderer.EnableDecodedTextures(true);
    std::vector<uint16_t> texels(1024*16,0x3210),palette(1024);
    palette[1]=0x001f;palette[2]=0x83e0;palette[3]=0x7c00;
    renderer.UploadVram(0,16,texels.data());renderer.UploadVram(300,1,palette.data());
    std::vector<SceneVertex> vertices;
    for(const auto& p:std::array<std::array<float,2>,6>{{{-1,-1},{1,-1},{1,1},{-1,-1},{1,1},{-1,1}}}){
        SceneVertex v{};v.pos[0]=p[0];v.pos[1]=p[1];v.pos[2]=-3;
        v.color[0]=.7f;v.color[1]=.6f;v.color[2]=.8f;
        v.flags=kTextured;v.clut=300u<<16;v.texel[0]=(p[0]+1)*7;v.texel[1]=(p[1]+1)*7;vertices.push_back(v);
    }
    renderer.SetVertices(0,vertices);
    DrawItem d;d.vertexCount=6;d.space=kSpaceWorld;for(int i=0;i<4;++i)d.mvp[i*5]=1;
    StereoViews views;for(int e=0;e<2;++e){const auto vp=View({e?.032f:-.032f,0,0},0,0);std::copy(vp.begin(),vp.end(),views.worldVP[e]);}
    renderer.SetStereoViews(views);
    for(uint32_t markers:{0u,kCourseDecal,kCourseSoft,kCourseDecal|kCourseSoft}) {
    for(auto& vertex:vertices)vertex.flags=kTextured|markers;
    renderer.SetVertices(0,vertices);
    for(bool multiview:{false,true})for(bool smooth:{false,true})for(int samples:{1,2}){
        RenderOptions options;options.msaa=samples;options.smoothTextures=smooth;renderer.SetOptions(options);
        renderer.CreateStereoTarget({256,256},VK_FORMAT_R8G8B8A8_UNORM,multiview);
        for(int pass:{0,1,2}){
            d.stpPass=uint32_t(pass);d.blend=pass==2?0:kBlendOpaque;
            Reference(true);const auto baseline=renderer.CaptureStereoForAudit({d},1);
            const auto count=renderer.CachedWorldDrawsForAudit();
            Reference(false);const auto actual=renderer.CaptureStereoForAudit({d},1);
            if(renderer.CachedWorldDrawsForAudit()==count)throw std::runtime_error("compact world path was not exercised");
            if(actual!=baseline)throw std::runtime_error("cached world differs from reference in stereo");
        }
    }
    }
    std::cout<<"Cached world matches general cached shader: both eyes, multiview/sequential, nearest/smooth, MSAA1/2, opaque/STP passes\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
