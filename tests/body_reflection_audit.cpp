#include "offscreen_car_audit.h"
#include "gt2view/scene_assets.h"
#include "gt2export/png_writer.h"
#include "gt2formats/png_reader.h"
#include <fstream>
#include <iostream>
using namespace gt2view;
int main(int argc,char** argv){try{
 if(argc<5)throw std::runtime_error("disc pack output car...");
 gt2::DiscImage disc(argv[1]);gt2::GtfsVolume vol(disc);gt2::gt4ModelSetRoot=argv[2];
 const std::filesystem::path out=argv[3];std::filesystem::create_directories(out);
 Device device;VkContext ctx(device.existing);VkSceneRenderer renderer(ctx,{640,480},VK_FORMAT_R8G8B8A8_UNORM);
 RenderOptions options;options.msaa=std::getenv("GT2_AUDIT_MSAA")?unsigned(std::stoul(std::getenv("GT2_AUDIT_MSAA"))):1;options.smoothTextures=true;renderer.SetOptions(options);renderer.EnableDecodedTextures(true);
 const bool stereo=std::getenv("GT2_AUDIT_STEREO")!=nullptr;
 if(stereo)renderer.CreateStereoTarget({640,480},VK_FORMAT_R8G8B8A8_UNORM,true);
 const auto track=gt2::ParseTrack(vol.Read("crsobj/seatt_s.tro"));
 std::ofstream report(out/"results.csv");report<<"car,player,chunk,changed,max_delta\n";size_t failures=0;
 for(int a=4;a<argc;++a)for(bool player:{true,false}){
  SceneAssets assets(renderer,vol,player);assets.SetGt4Enabled(true);assets.UseTrack("seatt_s",track);int slot=assets.UseCar(argv[a]);
  if(slot<0 || !assets.UsesGt4(slot))throw std::runtime_error("missing GT4 model");
  for(size_t chunk:{size_t(0),size_t(35)}){
   std::array<float,3> probe{};for(size_t k=0;k<3;++k)probe[k]=float(track.chunks.at(chunk).centre[k]/65536.);probe[1]+=.8f;assets.UpdatePaintProbe(probe);
   const float identity[]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
   const std::array<std::array<float,3>,3> axes{{{1,0,0},{0,-1,0},{0,0,-1}}};assets.UpdateCarReflection(slot,identity,axes);
   const bool rear=std::getenv("GT2_AUDIT_REAR")!=nullptr;
   std::array<float,3> eye=rear?std::array<float,3>{0,2.0f,3.5f}:std::array<float,3>{-3.0f,1.7f,4.2f};
   float yaw=rear?0.f:35.f,pitch=rear?-15.f:-12.f;
   if(const char* angle=std::getenv("GT2_AUDIT_YAW")) {
    yaw=std::stof(angle);const float radians=yaw*3.14159265f/180.f;
    eye={-4.2f*std::sin(radians),1.7f,4.2f*std::cos(radians)};pitch=-12.f;
   }
   if(const char* height=std::getenv("GT2_AUDIT_HEIGHT"))eye[1]=std::stof(height);
   if(const char* tilt=std::getenv("GT2_AUDIT_PITCH"))pitch=std::stof(tilt);
   auto vp=View(eye,yaw,pitch);for(size_t col=0;col<4;++col){vp[col*4]*=1.8f;vp[col*4+1]*=1.8f;}StereoViews views;auto stereoVp=View({0,0,0},yaw,pitch);
   for(size_t col=0;col<4;++col){stereoVp[col*4]*=1.8f;stereoVp[col*4+1]*=1.8f;}
   for(int e=0;e<2;++e)std::copy(stereoVp.begin(),stereoVp.end(),views.worldVP[e]);renderer.SetStereoViews(views);
   std::array<float,16> relative;std::copy_n(identity,16,relative.begin());for(size_t k=0;k<3;++k)relative[12+k]=-eye[k];
   std::array<std::vector<uint8_t>,2> frames;
   const std::string name=std::string(argv[a])+(player?"-player-":"-opponent-")+std::to_string(chunk);
   for(int on=0;on<2;++on){gt2::carReflections=on!=0;std::vector<DrawItem> draws;assets.AppendCarItems(draws,slot,stereo?relative.data():vp.data(),0,0);
    if(std::getenv("GT2_AUDIT_HIDE_DONOR_WHEELS"))
     std::erase_if(draws,[](const auto& d){return d.blend==kBlendOpaque && d.firstVertex>=SceneAssets::kCarVertexBase && d.firstVertex<SceneRenderer::kModelSetVertexBase;});
    for(auto& d:draws)d.space=kSpaceWorld;SortModelTransparency(draws);std::fill_n(renderer.clearColor,3,.1f);
    const auto path=(out/(name+(on?"-on.png":"-off.png"))).string();
    if(stereo){frames[on]=renderer.CaptureStereoForAudit(draws,draws.size());gt2::WritePngRgba(path,640,960,frames[on]);}
    else {renderer.Draw(draws,path,draws.size());frames[on]=gt2::ReadPngFile(path).rgba;}
   }
   size_t changed=0;int maximum=0;
   for(size_t p=0;p<frames[0].size();p+=4){int delta=0;for(size_t c=0;c<3;++c)delta=std::max(delta,std::abs(int(frames[1][p+c])-int(frames[0][p+c])));changed+=delta>3;maximum=std::max(maximum,delta);}
   report<<argv[a]<<','<<player<<','<<chunk<<','<<changed<<','<<maximum<<'\n';report.flush();std::cout<<name<<" changed "<<changed<<" max "<<maximum<<std::endl;failures+=changed<50;
  }
 }
 return failures?1:0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 2;}}
