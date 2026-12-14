#include "offscreen_car_audit.h"
#include "gt2export/car_mesh.h"
#include "gt2export/png_writer.h"
#include "gt2formats/png_reader.h"
#include "gt2vfs/gtfs.h"
#include <filesystem>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
    try {
        if (argc != 3) throw std::runtime_error("stock livery audit disc output");
        gt2::DiscImage disc(argv[1]); gt2::GtfsVolume volume(disc);
        const std::filesystem::path output = argv[2]; std::filesystem::create_directories(output);
        Device device; gt2view::VkContext context(device.existing);
        constexpr uint32_t size = 768;
        gt2view::VkSceneRenderer renderer(context,{size,size},VK_FORMAT_R8G8B8A8_UNORM);
        renderer.CreateStereoTarget({size,size},VK_FORMAT_R8G8B8A8_UNORM,true);
        std::ofstream report(output/"livery.csv"); report << "model,mode,angle,distance,expected,visible,missing\n";
        struct Fixture { const char* id; std::vector<size_t> polygons; bool rear = false; };
        const Fixture fixtures[] = {{"nt32r",{34,35}},{"gatlr",{85}},{"ils4r",{181,182,228,229}},{"n2m4n",{140,185},true}};
        bool passed = true;
        for (const auto& fixture : fixtures) {
            const auto model = gt2::ParseCarModel(volume.Read(std::string("carobj/")+fixture.id+".cdo"));
            const auto& lod = model.lods.front(); const auto offsets = gt2::CarDecalOutsets(lod);
            gt2::CarMeshOptions options; options.wheels=false;
            options.polygonOffsets=&offsets;
            const auto mesh = gt2::BuildCarMesh(model,options);
            std::vector<gt2view::SceneVertex> body, decal;
            size_t cursor=0;
            for (size_t p=0;p<lod.polygons.size();++p) {
                const bool selected = std::find(fixture.polygons.begin(),fixture.polygons.end(),p)!=fixture.polygons.end();
                for (size_t k=0;k<(lod.polygons[p].IsQuad()?6u:3u);++k) {
                    const auto& v=mesh.at(cursor++); gt2view::SceneVertex vertex{};
                    std::copy_n(v.pos,3,vertex.pos);
                    vertex.color[selected?0:1]=1;
                    vertex.flags=(v.cullBack?gt2view::kCullBack:0u)|gt2view::kCarNear|(uint32_t(v.nearTier)<<gt2view::kNearTierShift) | (v.decalNear && !std::getenv("GT2_AUDIT_DISABLE_DECAL_PRIORITY")?gt2view::kStockDecalNear:0u);
                    (selected?decal:body).push_back(vertex);
                }
            }
            if (decal.empty()) throw std::runtime_error("empty livery fixture");
            renderer.SetVertices(0,body); renderer.SetVertices(uint32_t(body.size()),decal);
            for (bool stereo : {false,true}) for (float range : {2.5f,5.f}) for (int offset : {-15,0,15}) {
                const float distance = fixture.rear ? range+2.f : range;
                const int angle = fixture.rear ? offset : 180+2*offset;
                const float radians=float(angle)*3.14159265f/180.f;
                const auto vp=View({-distance*std::sin(radians),.8f+distance*(fixture.rear ? .1f : .4f),distance*std::cos(radians)},float(angle),fixture.rear ? -6.f : -22.f);
                gt2view::StereoViews views;
                for (int eye=0;eye<2;++eye)std::copy(vp.begin(),vp.end(),views.worldVP[eye]);
                renderer.SetStereoViews(views);
                gt2view::DrawItem panel; panel.space=gt2view::kSpaceWorld;
                panel.mvp[0]=panel.mvp[5]=panel.mvp[10]=panel.mvp[15]=1; panel.vertexCount=uint32_t(body.size());
                auto label=panel; label.firstVertex=uint32_t(body.size());label.vertexCount=uint32_t(decal.size());
                const auto prefix=std::string(fixture.id)+(stereo?"-stereo-":"-mono-")+std::to_string(angle)+"-"+std::to_string(distance);
                const auto capture=[&](std::vector<gt2view::DrawItem> draws,const char* suffix) {
                    if(stereo)return renderer.CaptureStereoForAudit(draws,draws.size());
                    for(auto& draw:draws)std::copy(vp.begin(),vp.end(),draw.mvp);
                    const auto path=(output/(prefix+suffix)).string();
                    renderer.Draw(draws,path,draws.size());renderer.WaitFrame();
                    return gt2::ReadPngFile(path).rgba;
                };
                auto reference=capture({label},"-expected.png");
                auto actual=capture({panel,label},"-actual.png");
                auto red=[](const auto& image,size_t p){return image[p*4]>200 && image[p*4+1]<30;};
                size_t expected=0,visible=0;
                for(size_t y=1;y+1<size;++y)for(size_t x=1;x+1<size;++x){
                    size_t p=y*size+x;
                    if(!red(reference,p)||!red(reference,p-1)||!red(reference,p+1)||!red(reference,p-size)||!red(reference,p+size))continue;
                    ++expected;visible+=red(actual,p);
                }
                const size_t missing=expected-visible;
                report<<fixture.id<<','<<(stereo?"stereo":"mono")<<','<<angle<<','<<distance<<','<<expected<<','<<visible<<','<<missing<<'\n';
                passed &= expected>20 && missing<=std::max(size_t(4),expected/100);
                gt2::WritePngRgba((output/(prefix+"-expected.png")).string(),size,size,std::span(reference.data(),size*size*4));
                gt2::WritePngRgba((output/(prefix+"-actual.png")).string(),size,size,std::span(actual.data(),size*size*4));
                std::cout<<prefix<<" expected="<<expected<<" missing="<<missing<<std::endl;
            }
        }
        return passed?0:1;
    } catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 2;}
}
