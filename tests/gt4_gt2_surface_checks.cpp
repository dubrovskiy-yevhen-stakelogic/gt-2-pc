#include "gt2_course_surface.h"
#include "game/course/runway.h"
#include "game/sim/race_sim.h"
#include "gt2vfs/disc_image.h"
#include "gt2vfs/gtfs.h"
#include <bit>
#include <cmath>
#include <cstring>
#include <iostream>
#include <set>
#include <stdexcept>

int CheckCourse(const gt2::GtfsVolume& vol,const std::string& name){
    const auto tro=vol.Read("crsobj/"+name+".tro");const auto track=gt2::ParseTrack(tro);
    const auto extras=gt2::sim::BuildCourseExtras(track,tro);const gt2::sim::NativeCourse course(track,extras);
    const auto bytes=gt4::host::BuildGt2Runway(course.Surface(),extras.courseLength/65536.f);
    gt4::game::course::Runway runway;if(!runway.Attach(bytes.data(),bytes.size()))throw std::runtime_error("Invalid generated runway");
    auto referenceBytes=bytes;
    const auto read32=[&](size_t at){uint32_t v;std::memcpy(&v,bytes.data()+at,4);return v;};
    const auto write16=[&](size_t at,uint16_t v){std::memcpy(referenceBytes.data()+at,&v,2);};
    const auto write32=[&](size_t at,uint32_t v){std::memcpy(referenceBytes.data()+at,&v,4);};
    write32(0x0c,0);
    const auto globalSegments=uint32_t(referenceBytes.size());referenceBytes.resize(referenceBytes.size()+2*track.chunks.size());
    write32(0x64,globalSegments);write16(0x3e,uint16_t(track.chunks.size()));
    for(size_t i=0;i<track.chunks.size();++i)write16(globalSegments+2*i,uint16_t(i));
    uint16_t cellCount;std::memcpy(&cellCount,bytes.data()+0x4a,2);
    for(unsigned i=0;i<cellCount;++i){write16(read32(0x7c)+16*i+2,uint16_t(track.chunks.size()));write16(read32(0x7c)+16*i+4,0);}
    gt4::game::course::Runway reference;reference.Attach(referenceBytes.data(),referenceBytes.size());
    size_t checked=0,misses=0,wrong=0,vertical=0,distanceChecks=0;float maximum=0;
    for(size_t ci=0;ci<track.chunks.size();++ci){
        const auto& chunk=track.chunks[ci];std::set<uint16_t> used;
        for(const auto& cell:course.Surface().grids[ci].cells)used.insert(cell.begin(),cell.end());
        for(auto pi:used){const auto& polygon=chunk.road.polygons[pi];const unsigned count=polygon.IsQuad()?4:3;
            int64_t area=0;
            for(unsigned k=0;k<count;++k){
                const auto& a=chunk.road.vertices[polygon.vertex[k]];
                const auto& b=chunk.road.vertices[polygon.vertex[(k+1)%count]];
                area+=int64_t(a.x)*b.y-int64_t(a.y)*b.x;
            }
            // Vertical kerb faces have no road footprint. GT2's zero-denominator
            // fallback is a centroid height, not a suspension contact plane.
            if(area==0){++vertical;continue;}
            for(unsigned sample=0;sample<count+1;++sample){
                double x=0,z=0;double total=0;
                for(unsigned k=0;k<count;++k){const double weight=sample==k?4:1;const auto& v=chunk.road.vertices[polygon.vertex[k]];x+=v.x*weight;z+=v.y*weight;total+=weight;}
                // GT2 selects the quad sector on a 1/64 m grid. Compare on that
                // same grid; fractional positions can select a different spoke.
                int32_t point[3]={int32_t(uint32_t(chunk.centre[0])&0xffc00000u)+int32_t(std::floor(x/total))*1024,0,
                                 int32_t(uint32_t(chunk.centre[2])&0xffc00000u)+int32_t(std::floor(z/total))*1024};
                const auto selected=gt2::sim::FindRoadPolygonAt(chunk,course.Surface().grids[ci],point);
                if(selected!=pi)continue;
                const auto expected=gt2::sim::InterpolateRoadHeight(chunk,polygon,point)/65536.f;
                const uint32_t query[]={std::bit_cast<uint32_t>(point[0]/65536.f),std::bit_cast<uint32_t>(expected+.1f),std::bit_cast<uint32_t>(point[2]/65536.f)};
                gt4::game::course::HitRecord hit{};++checked;
                const bool found=gt4::game::course::RaycastDown(runway,&hit,query);
                gt4::game::course::HitRecord full{};
                if(found!=gt4::game::course::RaycastDown(reference,&full,query) || std::memcmp(&full,&hit,sizeof(hit))!=0)
                    throw std::runtime_error("Wheel contact differs from full triangle search");
                if(!found){++misses;continue;}
                if(checked%32==0){
                    for(float delta:{-1.f,0.f,1.f}){
                        uint32_t p[3]={std::bit_cast<uint32_t>(std::bit_cast<float>(query[0])+delta),query[1],query[2]};
                        uint16_t indexedState[2]={uint16_t(hit.w[11]),uint16_t(hit.w[11]>>16)};
                        uint16_t referenceState[2]={indexedState[0],indexedState[1]};
                        if(gt4::game::course::CourseDistance(runway,p,indexedState)!=gt4::game::course::CourseDistance(reference,p,referenceState))
                            throw std::runtime_error("indexed course distance differs from full segment search");
                        ++distanceChecks;
                    }
                }
                const float error=std::abs(std::bit_cast<float>(hit.w[1])-expected);maximum=std::max(maximum,error);
                const auto sourceSurface=(polygon.flags>>9)&15;
                const auto expectedSurface=sourceSurface==6?5:sourceSurface;
                if(error>.005f || hit.w[3]!=expectedSurface){
                    if(wrong<8)std::cerr<<"Mismatch chunk="<<ci<<" polygon="<<pi<<" error="<<error<<" surface="<<hit.w[3]<<'\n';
                    ++wrong;
                }
            }
        }
    }
    std::cout<<name<<": probes="<<checked<<" misses="<<misses<<" mismatches="<<wrong<<" maxHeightError="<<maximum<<" verticalFaces="<<vertical<<" distanceChecks="<<distanceChecks<<" bytes="<<bytes.size()<<'\n';
    return checked && !misses && !wrong?0:1;
}
int main(int argc,char** argv){try{
    if(argc<2)throw std::runtime_error("disc directory [course|--all]");
    gt2::DiscImage disc(argv[1]);gt2::GtfsVolume vol(disc);
    const std::string requested=argc>2?argv[2]:"seattle";
    if(requested!="--all")return CheckCourse(vol,requested);
    std::set<std::string> names;
    for(const auto& file:vol.Files()){
        if(!file.path.starts_with("crsobj/"))continue;
        auto name=file.path.substr(7);
        if(name.ends_with(".gz"))name.resize(name.size()-3);
        if(name.ends_with(".tro"))names.insert(name.substr(0,name.size()-4));
    }
    unsigned failed=0;
    for(const auto& name:names){
        try{failed+=CheckCourse(vol,name)!=0;}
        catch(const std::exception& e){++failed;std::cerr<<name<<": "<<e.what()<<'\n';}
    }
    std::cout<<"courses="<<names.size()<<" failed="<<failed<<'\n';
    return names.empty() || failed?1:0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
