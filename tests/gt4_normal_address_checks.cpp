#include "offscreen_car_audit.h"
#include "gt2formats/png_reader.h"
#include <filesystem>
#include <iostream>
using namespace gt2view;
int main(int argc,char** argv){try{
 if(argc!=2)throw std::runtime_error("output directory required");
 const std::filesystem::path out=argv[1];std::filesystem::create_directories(out);
 Device device;VkContext context(device.existing);VkSceneRenderer renderer(context,{64,64},VK_FORMAT_R8G8B8A8_UNORM);
 StereoViews views{};for(int eye=0;eye<2;++eye)for(auto* matrix:{views.worldVP[eye],views.skyVP[eye],views.hudVP[eye]})matrix[0]=matrix[5]=matrix[10]=matrix[15]=1;renderer.SetStereoViews(views);
 NativeSceneLighting light;light.direction={0,1,0,0};light.ambient={0,0,0,0};light.diffuse={1,1,1,0};light.specular={0,0,0,0};renderer.SetNativeSceneLighting(light);
 NativeModelMaterial material{};material.values[4]=material.values[5]=material.values[6]=1;material.values[16]=1;material.values[18]=1;
 renderer.SetNativeModelMaterials(0,{material});
 const float xy[6][2]={{-.8f,-.7f},{-.2f,-.7f},{-.2f,.7f},{-.8f,-.7f},{-.2f,.7f},{-.8f,.7f}};
 std::vector<SceneVertex> vertices(12);std::vector<NativeModelVertex> native(12);
 for(size_t i=0;i<12;++i){auto& v=vertices[i];v.pos[0]=xy[i%6][0]+(i>=6?1.f:0.f);v.pos[1]=xy[i%6][1];v.pos[2]=.5f;v.color[0]=v.color[1]=v.color[2]=1;v.flags=kModelNative;native[i].normal={0,i<6?1.f:-1.f,0};native[i].materialAlpha=0xffff0000u;}
 renderer.SetVertices(SceneRenderer::kModelSetVertexBase,vertices);renderer.SetNativeModelVertices(0,native);
 DrawItem item;item.firstVertex=SceneRenderer::kModelSetVertexBase;item.vertexCount=12;item.space=kSpaceWorld;item.mvp[0]=item.mvp[5]=item.mvp[10]=item.mvp[15]=1;
 for(bool stereo:{false,true}){
  std::vector<uint8_t> pixels;
  if(stereo){renderer.CreateStereoTarget({64,64},VK_FORMAT_R8G8B8A8_UNORM,true);pixels=renderer.CaptureStereoForAudit({item},1);}
  else{const auto path=out/"normals-mono.png";renderer.Draw({item},path.string(),1);pixels=gt2::ReadPngFile(path.string()).rgba;}
  const int lit=pixels[(32*64+16)*4],dark=pixels[(32*64+48)*4];
  std::cout<<(stereo?"stereo":"mono")<<" normal +Y="<<lit<<" -Y="<<dark<<std::endl;
  if(std::max(lit,dark)<200 || std::min(lit,dark)>10)throw std::runtime_error("Native normals did not follow vertex attributes");
 }
 std::cout<<"Native normal addressing GPU regression passed"<<std::endl;return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}}
