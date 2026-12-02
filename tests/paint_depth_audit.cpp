// A hidden paint surface must not be lifted through an opaque foreground.
#include "offscreen_car_audit.h"
#include "gt2formats/png_reader.h"
#include <filesystem>
#include <iostream>
int main(int argc,char** argv){
    try{
        if(argc!=2)throw std::runtime_error("paint depth audit output");
        const auto output=std::filesystem::absolute(argv[1]).lexically_normal();
        if(!output.string().starts_with(std::filesystem::absolute("work").string()+std::string(1,std::filesystem::path::preferred_separator)))throw std::runtime_error("output must be under work");
        std::filesystem::create_directories(output);
        Device device;gt2view::VkContext context(device.existing);gt2view::VkSceneRenderer renderer(context,{256,256},VK_FORMAT_R8G8B8A8_UNORM);
        const uint32_t pixel=0xff553311;renderer.UploadExternalTexture(0,1,&pixel);
        auto surface=[](float z,bool paint){std::vector<gt2view::SceneVertex> vertices;
            for(const auto& p:std::array<std::array<float,2>,6>{{{-1,-1},{1,-1},{-1,1},{-1,1},{1,-1},{1,1}}}){gt2view::SceneVertex v{};v.pos[0]=p[0];v.pos[1]=p[1];v.pos[2]=z;
                v.color[0]=.08f;v.color[1]=.15f;v.color[2]=.3f;
                if(paint){v.flags=gt2view::kTextured|gt2view::kExternalTexture|gt2view::kModelReflection|gt2view::kModelOpaque;v.clut=65537;v.color[0]=0;v.color[1]=0;v.color[2]=1;}vertices.push_back(v);}
            return vertices;};
        renderer.SetVertices(0,surface(-3,false));renderer.SetVertices(6,surface(-3.001f,true));renderer.SetVertices(12,surface(-2.999f,true));
        const auto camera=View({0,0,0},0,0);gt2view::DrawItem base;base.vertexCount=6;std::copy(camera.begin(),camera.end(),base.mvp);
        auto hidden=base;hidden.firstVertex=6;hidden.blend=1;auto visible=hidden;visible.firstVertex=12;
        renderer.Draw({base},(output/"base.png").string(),0);
        renderer.Draw({base,hidden},(output/"hidden.png").string(),0);
        renderer.Draw({base,visible},(output/"visible.png").string(),0);
        const auto plain=gt2::ReadPngFile((output/"base.png").string()),covered=gt2::ReadPngFile((output/"hidden.png").string()),exposed=gt2::ReadPngFile((output/"visible.png").string());
        bool active=false;
        for(int y=124;y<=132;++y)for(int x=124;x<=132;++x)for(size_t c=0;c<3;++c){const size_t at=size_t(y*256+x)*4+c;if(plain.rgba[at]!=covered.rgba[at])throw std::runtime_error("hidden paint leaked through opaque surface");active|=plain.rgba[at]!=exposed.rgba[at];}
        if(!active)throw std::runtime_error("visible paint bypassed the clearcoat shader");
        // Mixed native alpha ranges must retain each material's depth state.
        // The last panel has an alpha-test hole: it must not acquire depth.
        using namespace gt2view;
        std::vector<SceneVertex> panels;
        std::vector<NativeModelVertex> native;
        for(int panel=0;panel<3;++panel) {
            auto quad=surface(-3,false);
            for(auto& v:quad) {
                v.pos[0]=v.pos[0]*.5f+float(panel)-1.f;
                v.flags=kModelNative|kModelBlend|(panel!=1?kNativeBlendDepthWrite:0);
                panels.push_back(v);
                NativeModelVertex n;n.normal={0,0,1};n.materialAlpha=panel==2?0u:16384u<<16;native.push_back(n);
            }
        }
        auto marker=surface(-3.5f,false);
        for(auto& v:marker){v.pos[0]*=2;v.flags=kModelNative|kModelReflection|kAuditWheelColor;panels.push_back(v);
            NativeModelVertex n;n.normal={0,0,1};n.materialAlpha=32768u<<16;native.push_back(n);}
        const auto first=SceneRenderer::kModelSetVertexBase;
        renderer.SetVertices(first,panels);renderer.SetNativeModelVertices(0,native);
        NativeModelMaterial material;material.values[18]=6;renderer.SetNativeModelMaterials(0,{material});
        DrawItem glass;glass.firstVertex=first;glass.vertexCount=18;glass.blend=kBlendAlpha;glass.stpPass=3;glass.space=kSpaceWorld;
        std::copy(camera.begin(),camera.end(),glass.mvp);
        auto late=glass;late.firstVertex+=18;late.vertexCount=6;late.blend=kBlendNativeEnvironment;late.stpPass=0;
        for(unsigned samples:{1u,4u}) {
            RenderOptions options;options.msaa=samples;renderer.SetOptions(options);
            const auto prefix=output/("native-"+std::to_string(samples));
            renderer.Draw({glass},prefix.string()+"-base.png",1);
            renderer.Draw({glass,late},prefix.string()+"-late.png",2);
            const auto before=gt2::ReadPngFile(prefix.string()+"-base.png"),after=gt2::ReadPngFile(prefix.string()+"-late.png");
            for(int panel=0;panel<3;++panel) {
                const size_t at=size_t(128*256+92+36*panel)*4;
                bool changed=false;for(size_t c=0;c<3;++c)changed|=before.rgba[at+c]!=after.rgba[at+c];
                if(changed!=(panel!=0))throw std::runtime_error("native blended depth/alpha-mask regression");
            }
        }
        std::cout<<"Hidden clearcoat, mixed native blend depth and alpha-test holes: passed\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
