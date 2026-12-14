#include "gt2_course_surface.h"
#include "gt2formats/json.h"
#include <set>
#include "vehicle_arena.h"
#include "game/sim/race_sim.h"
#include "gt2vfs/disc_image.h"
#include "gt2vfs/gtfs.h"
#include <bit>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>

int main(int argc,char** argv){try{
    if(argc<3)throw std::runtime_error("GT2 disc directory, GT4 native data directory, [course]");
    gt2::DiscImage disc(argv[1]);gt2::GtfsVolume vol(disc);
    const auto tro=vol.Read("crsobj/"+std::string(argc>3?argv[3]:"seattle")+".tro");const auto track=gt2::ParseTrack(tro);
    const auto extras=gt2::sim::BuildCourseExtras(track,tro);const gt2::sim::NativeCourse course(track,extras);
    const auto bytes=gt4::host::BuildGt2Runway(course.Surface(),extras.courseLength/65536.f);
    const auto catalogueBytes=vol.Read("carparam/gt4_expansion.json");
    const auto catalogue=gt2::json::Parse(std::string_view(reinterpret_cast<const char*>(catalogueBytes.data()),catalogueBytes.size()));
    std::set<std::string> labels;
    const auto& entries=catalogue.Require("cars");
    for(size_t i=0;i<entries.Size();++i)labels.insert(entries.At(i).Require("label").AsString());
    if(labels.empty())throw std::runtime_error("Empty installed GT4 catalogue");
    const auto& start=track.chunks.at(0);const auto& next=track.chunks.at(start.next);
    const float yaw=std::atan2(-(next.origin[2]-start.origin[2])/65536.f,(next.origin[0]-start.origin[0])/65536.f);
    size_t tested=0,failed=0;
    for(const auto& label:labels){
        if(argc>4 && label!=argv[4])continue;
        try{
            gt4::host::VehicleArena arena(argv[2]);arena.LoadHostCourse(bytes);
            const auto car=arena.Add(label).car;
            arena.Place(0,start.origin[0]/65536.f,start.origin[1]/65536.f,start.origin[2]/65536.f,yaw);
            const auto g=arena.Guest();float peak=0;
            for(unsigned tick=0;tick<120;++tick){
                arena.Step(0,0,1,0);
                peak=std::max(peak,std::bit_cast<float>(g.U32(car+0x640)));
            }
            if(peak<1)for(unsigned tick=120;tick<1200 && peak<1;++tick){
                arena.Step(0,0,1,0);
                peak=std::max(peak,std::bit_cast<float>(g.U32(car+0x640)));
            }
            if(!std::isfinite(peak) || peak<1)
                throw std::runtime_error("Car did not accelerate: peak="+std::to_string(peak));
            if(argc>4)std::cout<<label<<" peak="<<peak<<std::endl;
            ++tested;
        }catch(const std::exception& e){++failed;std::cerr<<label<<": "<<e.what()<<std::endl;}
        if((tested+failed)%25==0)std::cout<<"catalogue tested="<<tested<<" failed="<<failed<<std::endl;
    }
    std::cout<<"catalogue total="<<(tested+failed)<<" passed="<<tested<<" failed="<<failed<<std::endl;
    return failed || !tested?1:0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
