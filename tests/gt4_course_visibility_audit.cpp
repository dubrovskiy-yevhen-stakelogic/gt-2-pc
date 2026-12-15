#include "offscreen_car_audit.h"
#include "gt2view/scene_assets.h"
#include "gt2formats/track_json.h"
#include "gt2export/png_writer.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstdio>
static void Full(bool value) {
#ifdef _WIN32
    _putenv_s("GT2_AUDIT_ENABLE_COURSE_VISIBILITY","1");
    _putenv_s("GT2_AUDIT_NO_COURSE_VISIBILITY",value?"1":"");
#else
    setenv("GT2_AUDIT_ENABLE_COURSE_VISIBILITY","1",1);
    if(value)setenv("GT2_AUDIT_NO_COURSE_VISIBILITY","1",1);else unsetenv("GT2_AUDIT_NO_COURSE_VISIBILITY");
#endif
}
int main(int argc,char** argv){try{
    if(argc<4)throw std::runtime_error("disc pack output-under-work [course-substring] [stride]");
    const auto out=std::filesystem::absolute(argv[3]).lexically_normal();
    const auto rel=out.lexically_relative(std::filesystem::absolute("work"));
    if(rel.empty() || *rel.begin()=="..")throw std::runtime_error("output must be under work");
    std::filesystem::create_directories(out);
    gt2::DiscImage disc(argv[1]);gt2::GtfsVolume vol(disc);Device device;gt2view::VkContext context(device.existing);
    const uint32_t width=std::getenv("GT2_AUDIT_VIEW_WIDTH")?uint32_t(std::stoul(std::getenv("GT2_AUDIT_VIEW_WIDTH"))):320;
    const uint32_t height=width*3/4;
    gt2view::VkSceneRenderer renderer(context,{width,height},VK_FORMAT_R8G8B8A8_UNORM);
    gt2view::RenderOptions options;options.msaa=1;options.smoothTextures=true;renderer.SetOptions(options);
    renderer.CreateStereoTarget({width,height},VK_FORMAT_R8G8B8A8_UNORM,true);
    std::ofstream csv(out/"views.csv");csv<<"track,chunk,back,full_draws,pvs_draws,changed_pixels,max_delta\n";
    size_t failures=0,poses=0,tracks=0;
    for(const auto& file:std::filesystem::directory_iterator(std::filesystem::path(argv[2])/"tracks")) {
        const auto name=file.path().stem().string();
        if(file.path().extension()!=".json" || (argc>4 && name.find(argv[4])==std::string::npos))continue;
        const auto course=gt2::ResolveCourseFile(vol,gt2::ReadCourseFile(file.path().string()),file.path().string());
        if(course.track.chunks.empty())throw std::runtime_error("empty track "+name);
        gt2view::SceneAssets assets(renderer,vol,false);bool loaded=false;
        for(const auto& object:course.objects)if(object.courseGeometry && object.loaded){assets.UseCourseGeometry(*object.loaded);loaded=true;}
        if(!loaded)throw std::runtime_error("missing geometry "+name);
        const size_t stride=argc>5?std::max<size_t>(1,std::stoul(argv[5])):120;
        const bool single=std::getenv("GT2_AUDIT_POSE_CHUNK")!=nullptr;
        const size_t first=single?std::stoul(std::getenv("GT2_AUDIT_POSE_CHUNK")):0;
        const size_t end=single?std::min(first+1,course.track.chunks.size()):course.track.chunks.size();
        const int samples=std::getenv("GT2_AUDIT_JITTER")?8:1;
        for(size_t i=first;i<end;i+=stride)for(int back=0;back<2;++back)for(int sample=0;sample<samples;++sample) {
            const auto& a=course.track.chunks[i].origin;const auto& b=course.track.chunks[(i+1)%course.track.chunks.size()].origin;
            std::array<float,3> eye;for(size_t k=0;k<3;++k)eye[k]=float(a[k]/65536.);
            // Route origins can store a lateral offset rather than road elevation.
            // Sample the closest road vertex in this chunk for a ground-level camera.
            const auto& chunk=course.track.chunks[i];float nearest=1e30f;
            for(const auto& v:chunk.road.vertices){
                const float x=float(chunk.cellOrigin[0]/65536.)+v.x/64.f;
                const float z=float(chunk.cellOrigin[1]/65536.)+v.y/64.f;
                const float distance=(x-eye[0])*(x-eye[0])+(z-eye[2])*(z-eye[2]);
                if(distance<nearest){nearest=distance;eye[1]=v.z/64.f;}
            }
            eye[1]+=1.5f;eye[0]+=sample*.0001f;
            float yaw=std::atan2(float(b[0]-a[0]),float(a[2]-b[2]))*180.f/3.14159265f+float(back*180);
            if(const char* camera=std::getenv("GT2_AUDIT_CAMERA")) {
                if(std::sscanf(camera,"%f,%f,%f,%f",&eye[0],&eye[1],&eye[2],&yaw)!=4)throw std::runtime_error("camera requires x,y,z,yaw");
                eye[0]+=sample*.0001f;yaw+=back*180.f;
            }
            const float rad=yaw*3.14159265f/180;const std::array<float,3> right{std::cos(rad),0,std::sin(rad)};
            gt2view::StereoViews views;for(int e=0;e<2;++e){auto p=eye;for(size_t k=0;k<3;++k)p[k]+=right[k]*(e?.032f:-.032f);const auto vp=View(p,yaw,0);std::copy(vp.begin(),vp.end(),views.worldVP[e]);std::copy(vp.begin(),vp.end(),views.skyVP[e]);}
            renderer.SetStereoViews(views);const float identity[]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
            std::vector<gt2view::DrawItem> all,culled;
            Full(true);assets.AppendImportedCourse(all,identity,nullptr,eye.data(),views.worldVP,true);
            Full(false);assets.AppendImportedCourse(culled,identity,nullptr,eye.data(),views.worldVP,true);
            for(auto* items:{&all,&culled})for(auto& item:*items)item.space=gt2view::kSpaceWorld;
            const auto before=renderer.CaptureStereoForAudit(all,all.size());const auto after=renderer.CaptureStereoForAudit(culled,culled.size());
            if(sample==0 && back==0)if(const char* capture=std::getenv("GT2_AUDIT_CAPTURE")) {
                auto projected=all;
                for(auto& item:projected){float m[16]{};
                    for(int c=0;c<4;++c)for(int row=0;row<4;++row)for(int k=0;k<4;++k)m[c*4+row]+=views.worldVP[0][k*4+row]*item.mvp[c*4+k];
                    std::copy(m,m+16,item.mvp);
                }
                renderer.SaveCapture(capture,projected,projected.size());
            }
            size_t changed=0;int largest=0;
            for(size_t p=0;p<before.size();p+=4){int delta=0;for(size_t k=0;k<3;++k)delta=std::max(delta,std::abs(int(before[p+k])-int(after[p+k])));changed+=delta>1;largest=std::max(largest,delta);}
            csv<<name<<','<<i<<','<<back<<','<<all.size()<<','<<culled.size()<<','<<changed<<','<<largest<<'\n';csv.flush();++poses;
            if(changed)++failures;
            if(changed || std::getenv("GT2_AUDIT_DUMP_COURSE_VIEWS")){const auto base=name+"-"+std::to_string(i)+"-"+std::to_string(back)+(samples>1?"-j"+std::to_string(sample):"");gt2::WritePngRgba((out/(base+"-full.png")).string(),width,height*2,before);gt2::WritePngRgba((out/(base+"-pvs.png")).string(),width,height*2,after);}
        }
        ++tracks;std::cout<<name<<" tracks="<<tracks<<" poses="<<poses<<" failures="<<failures<<std::endl;
    }
    if(!tracks)throw std::runtime_error("no matching tracks");return failures?1:0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 2;}}
