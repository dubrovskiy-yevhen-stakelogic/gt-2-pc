#include "offscreen_car_audit.h"
#include "gt2view/steering_wheel.h"
#include <iostream>
using namespace gt2view;
int main(){try{
    Device device;VkContext context(device.existing);
    VkSceneRenderer renderer(context,{512,512},VK_FORMAT_R8G8B8A8_UNORM);
    RenderOptions options;options.msaa=2;options.smoothTextures=true;renderer.SetOptions(options);
    renderer.EnableDecodedTextures(true);renderer.CreateStereoTarget({512,512},VK_FORMAT_R8G8B8A8_UNORM,true);
    const float identity[]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    for(bool multiview:{false,true})for(bool smooth:{false,true})for(int samples:{1,2}) {
        options.msaa=samples;options.smoothTextures=smooth;renderer.SetOptions(options);
        renderer.CreateStereoTarget({512,512},VK_FORMAT_R8G8B8A8_UNORM,multiview);
        std::cerr<<"wheel build\n";
        const auto wheel=BuildSteeringWheel(renderer,.4f);
        renderer.SetVertices(500000,wheel);
        renderer.SetVertices(SceneRenderer::kCockpitVertexBase,std::vector<SceneVertex>(3));
        renderer.SetHandVertices(0,wheel);
        renderer.SetHandVertices(18432,wheel);
        StereoViews views;
        for(int e=0;e<2;++e){const auto vp=View({e?.032f:-.032f,0,1.5f},0,0);std::copy(vp.begin(),vp.end(),views.worldVP[e]);}
        renderer.SetStereoViews(views);std::fill_n(renderer.clearColor,3,.4f);
        DrawItem item;std::copy_n(identity,16,item.mvp);item.vertexCount=uint32_t(wheel.size());item.space=kSpaceWorld;item.cabinDepth=2;
        item.firstVertex=500000;
        std::cerr<<"wheel reference\n";
        const auto reference=renderer.CaptureStereoForAudit({item},1);
        size_t visible=0;for(size_t i=0;i<reference.size();i+=4)visible+=reference[i]<80;
        if(visible<1000)throw std::runtime_error("wheel raster reference is empty");
        for(uint32_t offset:{0u,18432u}) {
            item.firstVertex=SceneRenderer::kVrDrivingVertexBase+offset;
            std::cerr<<"wheel reserved "<<offset<<"\n";
            const auto actual=renderer.CaptureStereoForAudit({item},1);
            if(actual!=reference)throw std::runtime_error("reserved wheel range differs from external-texture reference");
        }
    }
    {
        std::vector<SceneVertex> cabin;
        for(auto p:std::array<std::array<float,2>,6>{{{-.7f,-.6f},{.6f,-.6f},{.6f,.7f},{-.7f,-.6f},{.6f,.7f},{-.7f,.7f}}}) {
            SceneVertex v{};v.pos[0]=p[0];v.pos[1]=p[1];v.pos[2]=p[0]*.3f;
            v.color[0]=(p[0]+1)*.4f;v.color[1]=(p[1]+1)*.3f;v.color[2]=.2f;cabin.push_back(v);
        }
        renderer.SetVertices(500000,cabin);renderer.SetVertices(SceneRenderer::kCockpitVertexBase,cabin);
        DrawItem d;std::copy_n(identity,16,d.mvp);d.vertexCount=6;d.space=kSpaceWorld;d.cabinDepth=1;
        for(bool multiview:{false,true})for(bool affine:{false,true})for(int samples:{1,2}) {
            options.affine=affine;options.msaa=samples;renderer.SetOptions(options);
            renderer.CreateStereoTarget({512,512},VK_FORMAT_R8G8B8A8_UNORM,multiview);
            d.firstVertex=500000;const auto reference=renderer.CaptureStereoForAudit({d},1);
            d.firstVertex=SceneRenderer::kCockpitVertexBase;const auto actual=renderer.CaptureStereoForAudit({d},1);
            if(actual!=reference)throw std::runtime_error("compact cabin differs from general shader");
        }
        options.affine=false;
    }
    {
        const std::array<uint32_t,4> pixels{0xff0000ffu,0xff00ff00u,0xffff0000u,0x00ffffffu};
        renderer.UploadHandTexture(2,2,pixels.data());
        std::vector<SceneVertex> hand;
        for(auto p:std::array<std::array<float,2>,6>{{{-.6f,-.6f},{.6f,-.6f},{.6f,.6f},{-.6f,-.6f},{.6f,.6f},{-.6f,.6f}}}) {
            SceneVertex v{};v.pos[0]=p[0];v.pos[1]=p[1];v.texel[0]=(p[0]+.6f)/1.2f;v.texel[1]=(p[1]+.6f)/1.2f;
            v.color[0]=.8f;v.color[1]=.5f;v.color[2]=.7f;v.flags=kTextured|kHandTexture;hand.push_back(v);
        }
        renderer.SetVertices(500000,hand);renderer.SetHandVertices(36864,hand);
        DrawItem d;std::copy_n(identity,16,d.mvp);d.vertexCount=6;d.space=kSpaceWorld;d.cabinDepth=2;
        for(bool multiview:{false,true})for(int samples:{1,2}) {
            options.msaa=samples;renderer.SetOptions(options);renderer.CreateStereoTarget({512,512},VK_FORMAT_R8G8B8A8_UNORM,multiview);
            d.firstVertex=500000;const auto reference=renderer.CaptureStereoForAudit({d},1);
            d.firstVertex=SceneRenderer::kVrDrivingVertexBase+36864;const auto actual=renderer.CaptureStereoForAudit({d},1);
            if(actual!=reference)throw std::runtime_error("compact hands differ from general shader");
        }
    }
    std::cout<<"VR wheel uploads match ordinary geometry in both eyes\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
