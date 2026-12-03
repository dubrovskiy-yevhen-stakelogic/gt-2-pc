#include "offscreen_car_audit.h"
#include "gt2view/scene_assets.h"
#include <iostream>
#include <numeric>
#include "gt2view/hud.h"
#include "gt2view/vr_driving_visuals.h"
#include "gt2formats/hd_media.h"
int main(int argc,char** argv){try{
    if(argc<4)throw std::runtime_error("disc course generated[0/1] [frames]");
    const int frames=argc>4?std::atoi(argv[4]):90;
    gt2::DiscImage disc(argv[1]);gt2::GtfsVolume vol(disc);
    const auto exe=gt2::LoadExeImage(disc);gt2::SetActiveProfile(gt2::ProfileOf(exe));
    if(std::getenv("GT2_BENCH_HD_UI")){gt2::hd::SetRoot(argv[1],exe.fileSha1);gt2::hd::SetEnabled(true);}
    const auto track=gt2::ParseTrack(vol.Read("crsobj/"+std::string(argv[2])+".tro"));
    gt2::generated::SetRoot(argv[1]);gt2::generated::SetEnabled(std::atoi(argv[3])!=0);
    Device device;gt2view::VkContext context(device.existing);
    gt2view::VkSceneRenderer renderer(context,{1280,960},VK_FORMAT_R8G8B8A8_UNORM);
    renderer.EnableDecodedTextures(true);renderer.SetFoveation(2);
    gt2view::RenderOptions options;options.msaa=2;options.smoothTextures=true;renderer.SetOptions(options);
    if(const char* pack=std::getenv("GT2_BENCH_MODELSET")){gt2::gt4ModelSetRoot=pack;gt2::gt4ModelSetEnabled=true;}
    gt2view::SceneAssets assets(renderer,vol,true);assets.UseTrack(argv[2],track);
    const int poseCount=std::getenv("GT2_BENCH_SWEEP")?16:1;
    for(int pose=0;pose<poseCount;++pose){
    std::array<float,3> eye{123,1.4f,-377.5f};float yaw=90;
    if(poseCount>1){const auto& chunk=track.chunks.at(size_t(pose)*track.chunks.size()/poseCount);
        for(int a=0;a<3;++a)eye[a]=float(chunk.origin[a]/65536.0);eye[1]+=1.4f;
        const auto& next=track.chunks.at(chunk.next);
        yaw=std::atan2(float(next.origin[0]-chunk.origin[0]),float(chunk.origin[2]-next.origin[2]))*180.f/3.14159265f;
    }
    std::cout<<"POSE "<<pose<<" eye="<<eye[0]<<","<<eye[1]<<","<<eye[2]<<" yaw="<<yaw<<std::endl;
    const auto vp=View(eye,yaw,0),sky=View({0,0,0},yaw,0);
    gt2view::SceneAssets::TrackView view;view.eye=eye;view.right={std::cos(yaw*.0174532925f),0,std::sin(yaw*.0174532925f)};view.forward={std::sin(yaw*.0174532925f),0,-std::cos(yaw*.0174532925f)};view.maxDetail=true;view.extendedDistance=-1;
    std::vector<gt2view::DrawItem> items,blend;
    assets.AppendBackdropItems(items,blend,sky.data());
    for(auto& item:items)item.space=gt2view::kSpaceSky;
    for(auto& item:blend)item.space=gt2view::kSpaceSky;
    const auto skyCount=items.size(),skyBlendCount=blend.size();
    assets.AppendTrackItems(items,blend,vp.data(),view);
    for(size_t i=skyCount;i<items.size();++i)items[i].space=gt2view::kSpaceWorld;
    for(size_t i=skyBlendCount;i<blend.size();++i)blend[i].space=gt2view::kSpaceWorld;
    items.insert(items.end(),blend.begin(),blend.end());
    if(std::getenv("GT2_BENCH_NO_AGGREGATE"))for(const auto& item:items){
        auto vertices=renderer.VerticesForAudit(item);
        for(auto& vertex:vertices)if(vertex.flags & gt2view::kExternalTexture)vertex.flags &= ~gt2view::kClampTextureRect;
        renderer.SetVerticesForAudit(item.firstVertex,vertices);
    }
    std::map<uint32_t,size_t> flags;
    for(const auto& item:items)for(const auto& v:renderer.VerticesForAudit(item))++flags[v.flags];
    for(const auto& [flag,count]:flags)std::cout<<"FLAGS "<<std::hex<<flag<<std::dec<<" "<<count<<std::endl;
    std::optional<gt2view::ProceduralCockpit> furniture;
    if(const char* model=std::getenv("GT2_BENCH_COCKPIT")) {
        const char* pack=std::getenv("GT2_BENCH_MODELSET");
        if(!pack)throw std::runtime_error("cockpit benchmark needs modelset");
        gt2::gt4ModelSetRoot=pack;gt2::gt4ModelSetEnabled=true;assets.SetGt4Enabled(true);
        const int slot=assets.UseCar(model);
        if(slot<0 || !assets.UsesGt4(slot))throw std::runtime_error("missing native benchmark car");
        const auto fit=assets.SlotCockpitFit(slot);
        const auto cabinView=View({fit.eye[0],fit.eye[1],fit.eye[2]},0,-15);
        if(std::getenv("GT2_BENCH_CABIN_ONLY"))items.clear();
        std::vector<gt2view::DrawItem> cabin;
        assets.AppendCockpitBodyItems(cabin,slot,cabinView.data(),0);
        furniture.emplace(renderer);
        furniture->Append(cabin,fit,cabinView.data(),0,0,0,1,false,0,0,nullptr,!assets.HasNativeGt4Interior(slot));
        for(auto& item:cabin)item.space=gt2view::kSpaceWorld;
        items.insert(items.end(),cabin.begin(),cabin.end());
        std::cout<<"CABIN "<<model<<" draws="<<cabin.size()<<std::endl;
    }
    std::optional<gt2view::VrDrivingVisuals> drivingVisuals;
    if(std::getenv("GT2_BENCH_DRIVING")) {
        drivingVisuals.emplace(renderer);gt2::vr::TrackedControllers tracking;gt2::vr::DrivingController controls;gt2::vr::DrivingSettings settings;settings.mode=1;
        for(int h=0;h<2;++h){tracking.gripValid[h]=true;tracking.gripPose[h].orientation[3]=1;
            tracking.gripPose[h].position[0]=h?.22f:-.22f;tracking.gripPose[h].position[1]=-.30f;tracking.gripPose[h].position[2]=-.45f;}
        const auto parent=View({0,0,0},0,0);const auto before=items.size();drivingVisuals->Append(items,tracking,controls,settings,parent.data());
        if(const char* part=std::getenv("GT2_BENCH_CONTROL_PART")) {
            items.erase(std::remove_if(items.begin()+before,items.end(),[&](const auto& item){
                const bool wheel=item.firstVertex==gt2view::SceneRenderer::kVrDrivingVertexBase+18432;
                return std::string(part)=="hands" ? wheel : !wheel;
            }),items.end());
        }
        std::cout<<"DRIVING draws="<<items.size()-before<<std::endl;
    }
    gt2view::StereoViews stereo;for(int e=0;e<2;++e)for(int i=0;i<4;++i)stereo.worldVP[e][i*5]=stereo.skyVP[e][i*5]=stereo.hudVP[e][i*5]=1;
    renderer.SetStereoViews(stereo);if(pose==0)renderer.CreateStereoTarget({2184,2288},VK_FORMAT_R8G8B8A8_UNORM,!std::getenv("GT2_BENCH_TWO_PASS"));
    renderer.SetExternalStereoImage(renderer.StereoImage());
    std::cout<<"FOVEATION "<<renderer.FoveationActive()<<" DYNAMIC "<<renderer.UsesDynamicRendering()<<std::endl;
    if(!renderer.FoveationActive() || !renderer.UsesDynamicRendering())throw std::runtime_error("VR benchmark requires active foveation and dynamic rendering");
    for(const auto& item:items)if(item.space!=gt2view::kSpaceWorld && item.space!=gt2view::kSpaceSky)throw std::runtime_error("course geometry routed through screen shader");
    if(std::getenv("GT2_BENCH_CABIN_FIRST"))std::stable_partition(items.begin(),items.end(),[](const auto& d){return d.cabinDepth && d.blend==gt2view::kBlendOpaque && !d.stpPass;});
    const size_t sceneCount=items.size();
    std::optional<gt2view::Hud> hud;
    if(std::getenv("GT2_BENCH_HUD")){
        hud.emplace(renderer,vol,gt2::LoadExeImage(disc),gt2::LoadOverlayImage(disc,gt2::kRaceOverlayIndex));
        hud->UseCourse(argv[2]);gt2view::HudFrame frame;frame.rpm=6000;frame.speedReadout=6000;frame.gear=3;frame.totalMs=45000;frame.lapMs=45000;frame.turbo=1;frame.tyrePanel=true;
        hud->Build(frame,2184.f/2288.f,items);
        std::cout<<"HUD draws="<<items.size()-sceneCount<<std::endl;
    }
    std::vector<double> gpu;
    for(int f=-30;f<frames;++f){renderer.DrawStereo(items,{},sceneCount);renderer.WaitFrame();if(f>=0)gpu.push_back(renderer.GpuMilliseconds());}
    if(const char* shot=std::getenv("GT2_BENCH_SHOT"))renderer.DrawStereo(items,shot,sceneCount);
    std::sort(gpu.begin(),gpu.end());
    std::cout<<"COURSE_GPU draws="<<items.size()<<" generated="<<argv[3]<<" median="<<gpu[gpu.size()/2]<<" mean="<<std::accumulate(gpu.begin(),gpu.end(),0.)/gpu.size()<<" min="<<gpu.front()<<" max="<<gpu.back()<<std::endl;
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}}
