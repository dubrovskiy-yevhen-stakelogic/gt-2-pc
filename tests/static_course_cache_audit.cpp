#include "offscreen_car_audit.h"
#include "gt2view/scene_assets.h"
#include "gt2export/png_writer.h"
#include <chrono>
#include <fstream>
#include <iostream>
int main(int argc,char** argv){try{
    if(argc<4)throw std::runtime_error("disc course output [HD root]");
    const std::filesystem::path output=argv[3];std::filesystem::create_directories(output);
    if(argc>4)gt2::generated::root=argv[4];
    gt2::DiscImage disc(argv[1]);gt2::GtfsVolume volume(disc);
    const std::string name=argv[2];const auto track=gt2::ParseTrack(volume.Read("crsobj/"+name+".tro"));
    Device device;gt2view::VkContext context(device.existing);
    gt2view::VkSceneRenderer renderer(context,{384,256},VK_FORMAT_R8G8B8A8_UNORM);
    renderer.EnableDecodedTextures(true);renderer.CreateStereoTarget({384,256},VK_FORMAT_R8G8B8A8_UNORM,true);
    gt2view::RenderOptions options;options.msaa=2;options.smoothTextures=true;renderer.SetOptions(options);
    gt2view::SceneAssets assets(renderer,volume,false);assets.UseTrack(name,track);
    if(assets.DroppedCourseVertices())throw std::runtime_error("geometry dropped");
    const float identity[]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    std::ofstream csv(output/"views.csv");csv<<"chunk,hd,distance,mode,draws,cpu_us\n";
    size_t cases=0,saved=0,baselineDraws=0;double referenceUs=0,preparedUs=0,batchedUs=0;
    for(size_t chunk=0;chunk<track.chunks.size();chunk+=std::max(size_t(1),track.chunks.size()/8))
    for(int hd=0;hd<(argc>4?2:1);++hd)for(float distance:{0.f,200.f,-1.f}) {
        gt2::generated::enabled=hd!=0;
        gt2view::SceneAssets::TrackView view;view.cameraChunk=int(chunk);view.extendedDistance=distance;
        view.maxDetail=chunk%2!=0;view.fullDetail=chunk%3==0;view.positionalBillboards=true;view.glows=true;
        const auto& at=track.chunks[chunk].centre;const auto& next=track.chunks[(chunk+1)%track.chunks.size()].centre;
        for(size_t k=0;k<3;++k)view.eye[k]=float(at[k]/65536.);view.eye[1]+=1.5f;
        const float yaw=std::atan2(float(next[0]-at[0]),float(at[2]-next[2]))+(chunk%2?3.14159265f:0.f);
        view.forward={std::sin(yaw),0,-std::cos(yaw)};view.right={std::cos(yaw),0,std::sin(yaw)};
        gt2view::StereoViews views;
        for(int eye=0;eye<2;++eye){auto position=view.eye;for(size_t k=0;k<3;++k)position[k]+=view.right[k]*(eye?.032f:-.032f);
            const auto vp=View(position,yaw*180.f/3.14159265f,0);std::copy(vp.begin(),vp.end(),views.worldVP[eye]);}
        renderer.SetStereoViews(views);std::vector<uint8_t> reference;size_t before=0;
        for(unsigned mode=0;mode<3;++mode){
            assets.SetCoursePreparation(mode!=0);assets.SetCourseBatching(mode==2);
            std::vector<gt2view::DrawItem> items,blend;
            auto prepare=[&]{items.clear();blend.clear();assets.AppendTrackItems(items,blend,identity,view);items.insert(items.end(),blend.begin(),blend.end());for(auto& d:items)d.space=gt2view::kSpaceWorld;};
            prepare();const auto image=renderer.CaptureStereoForAudit(items,items.size());renderer.WaitFrame();
            if(mode==0){reference=image;before=items.size();baselineDraws+=before;}
            else if(image!=reference){
                gt2::WritePngRgba((output/"reference.png").string(),384,512,reference);
                gt2::WritePngRgba((output/"candidate.png").string(),384,512,image);
                throw std::runtime_error("pixel mismatch chunk="+std::to_string(chunk)+" mode="+std::to_string(mode)+" distance="+std::to_string(distance));
            }
            if(mode==2){if(items.size()>before)throw std::runtime_error("batch count increased");saved+=before-items.size();}
            const auto start=std::chrono::steady_clock::now();for(int repeat=0;repeat<64;++repeat)prepare();
            const double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/64;
            if(mode==0)referenceUs+=us;else if(mode==1)preparedUs+=us;else batchedUs+=us;
            csv<<chunk<<','<<hd<<','<<distance<<','<<mode<<','<<items.size()<<','<<us<<'\n';
        }
        ++cases;
    }
    std::cout<<"cases="<<cases<<" pixel_mismatches=0 draws="<<baselineDraws<<" saved="<<saved
             <<" batch_bytes="<<assets.CourseBatchVertices()*sizeof(gt2view::SceneVertex)
             <<" reference_us="<<referenceUs/cases<<" prepared_us="<<preparedUs/cases<<" batched_us="<<batchedUs/cases<<'\n';
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
