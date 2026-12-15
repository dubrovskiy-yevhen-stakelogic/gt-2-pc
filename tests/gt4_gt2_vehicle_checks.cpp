#include "gt2_course_surface.h"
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
    gt4::host::VehicleArena arena(argv[2]);arena.LoadHostCourse(bytes);
    const auto car=arena.Add("r32_skyline_gtr_v_93").car;
    const auto& start=track.chunks.at(0);const auto& next=track.chunks.at(start.next);
    const float yaw=std::atan2(-(next.origin[2]-start.origin[2])/65536.f,(next.origin[0]-start.origin[0])/65536.f);
    arena.Place(0,start.origin[0]/65536.f,start.origin[1]/65536.f,start.origin[2]/65536.f,yaw);
    const auto g=arena.Guest();const auto f=[&](uint32_t off){return std::bit_cast<float>(g.U32(car+off));};
    for(unsigned surface=0;surface<7;++surface){
        const float rolling=std::bit_cast<float>(g.U32(0x620984+4*surface));
        const float expected=g.S16(0x620d0c+2*surface)*.01f;
        const float bumps=std::bit_cast<float>(g.U32(0x6209e4+4*surface));
        if(std::abs(rolling-expected)>0.00001f || std::abs(bumps-g.U8(0x620cf4+surface)*.001f)>0.00001f)
            throw std::runtime_error("Native race surface tables were not initialized from CORE");
    }
    float peak=0;
    for(unsigned i=0;i<360;++i){
        arena.Step(0,0,1,0);peak=std::max(peak,f(0x640));
        for(uint32_t offset:{0x104u,0x108u,0x10cu,0x648u,0x64cu,0x650u})
            if(!std::isfinite(f(offset)))throw std::runtime_error("Nonfinite motion");
    }
    if(peak<15)throw std::runtime_error("GT4 player did not accelerate on GT2 surface");
    for(unsigned i=0;i<180;++i)arena.Step(0,0,0,1);
    if(std::abs(f(0x640))>peak*.2f)throw std::runtime_error("GT4 brakes failed on GT2 surface");
    std::cout<<"acceleration peak="<<peak<<" braking speed="<<f(0x640)<<'\n';
    arena.Place(0,start.origin[0]/65536.f,start.origin[1]/65536.f+2,start.origin[2]/65536.f,yaw);
    // Native grid placement snaps to the road; lift the settled body afterwards.
    for(uint32_t offset:{0x10cu,0x13cu})g.SetU32(car+offset,std::bit_cast<uint32_t>(f(offset)+2.f));
    const float raised=f(0x10c);unsigned airborne=0,loaded=0;
    for(unsigned i=0;i<240;++i){
        arena.Step(0,0,0,1);unsigned contacts=0;
        for(unsigned wheel=0;wheel<4;++wheel)contacts+=f(356+236*wheel+72)>0;
        if(contacts==0)++airborne;else ++loaded;
    }
    std::cout<<"drop airborne="<<airborne<<" loaded="<<loaded<<" heightChange="<<raised-f(0x10c)<<'\n';
    if(!airborne || loaded<60 || raised-f(0x10c)<1)
        throw std::runtime_error("GT4 suspension did not fall and land on GT2 road");

    {
        auto offroadTrack=track;
        for(auto& chunk:offroadTrack.chunks)for(auto& polygon:chunk.road.polygons)
            polygon.flags=(polygon.flags & ~(15u<<9)) | (6u<<9);
        const gt2::sim::NativeCourse offroadCourse(offroadTrack,extras);
        const auto offroadBytes=gt4::host::BuildGt2Runway(offroadCourse.Surface(),extras.courseLength/65536.f);
        gt4::host::VehicleArena offroadArena(argv[2]);offroadArena.LoadHostCourse(offroadBytes);
        const auto offroadCar=offroadArena.Add("r32_skyline_gtr_v_93").car;
        offroadArena.Place(0,start.origin[0]/65536.f,start.origin[1]/65536.f,start.origin[2]/65536.f,yaw);
        const auto offroadGuest=offroadArena.Guest();unsigned contacts=0;
        for(unsigned tick=0;tick<120;++tick){
            offroadArena.Step(0,0,1,0);
            for(unsigned wheel=0;wheel<4;++wheel){
                const auto at=offroadCar+356+236*wheel;
                if(std::bit_cast<float>(offroadGuest.U32(at+72))<=0)continue;
                ++contacts;
                if(offroadGuest.U8(at+137)!=5)throw std::runtime_error("GT2 class 6 bypassed its fallback material");
            }
        }
        if(contacts<120)throw std::runtime_error("Missing fallback material contacts");
        std::cout<<"GT2 class 6: native fallback material contacts="<<contacts<<'\n';
    }
    {
        arena.Place(0,start.origin[0]/65536.f,start.origin[1]/65536.f,start.origin[2]/65536.f,yaw);
        const float before=f(0x10c);
        for(uint32_t offset:{0x104u,0x134u})g.SetU32(car+offset,std::bit_cast<uint32_t>(f(offset)+10000.f));
        unsigned misses=0;
        for(unsigned tick=0;tick<180;++tick){
            arena.Step(0,0,0,1);
            for(unsigned wheel=0;wheel<4;++wheel)misses+=g.U8(car+1976+52*wheel+48)!=0;
            if(!std::isfinite(f(0x10c)) || std::abs(f(0x10c)-before)>10)
                throw std::runtime_error("Missing road contact caused unbounded native motion");
        }
        if(misses<600)throw std::runtime_error("Missing-road fixture did not leave the GT2 surface");
        arena.Place(0,start.origin[0]/65536.f,start.origin[1]/65536.f,start.origin[2]/65536.f,yaw);
        unsigned restored=0;
        for(unsigned tick=0;tick<120;++tick){
            arena.Step(0,0,1,0);
            for(unsigned wheel=0;wheel<4;++wheel)restored+=g.U8(car+1976+52*wheel+48)==0;
        }
        if(restored<400 || f(0x640)<3)
            throw std::runtime_error("Native contacts did not recover after replacement on GT2 road");
        std::cout<<"missing road samples="<<misses<<" restored="<<restored<<" speed="<<f(0x640)<<'\n';
    }
    uint32_t triangles=0;uint16_t triangleCount=0;
    std::memcpy(&triangles,bytes.data()+0x78,4);
    std::memcpy(&triangleCount,bytes.data()+0x48,2);
    std::array<float,7> materialPeaks{};
    for(uint8_t surface=0;surface<=6;++surface){
        auto materialCourse=bytes;
        for(unsigned i=0;i<triangleCount;++i)materialCourse.at(triangles+12*i+6)=surface;
        gt4::host::VehicleArena materialArena(argv[2]);materialArena.LoadHostCourse(materialCourse);
        const auto materialCar=materialArena.Add("r32_skyline_gtr_v_93").car;
        materialArena.Place(0,start.origin[0]/65536.f,start.origin[1]/65536.f,start.origin[2]/65536.f,yaw);
        const auto materialGuest=materialArena.Guest();unsigned matching=0;float materialPeak=0;
        for(unsigned tick=0;tick<120;++tick){
            materialArena.Step(0,0,1,0);
            const float speed=std::bit_cast<float>(materialGuest.U32(materialCar+0x640));
            if(!std::isfinite(speed))throw std::runtime_error("Nonfinite speed on surface material");
            materialPeak=std::max(materialPeak,speed);
            for(unsigned wheel=0;wheel<4;++wheel){
                const auto at=materialCar+356+236*wheel;
                if(std::bit_cast<float>(materialGuest.U32(at+72))>0 && materialGuest.U8(at+137)==surface)++matching;
            }
        }
        materialPeaks[surface]=materialPeak;
        std::cout<<"surface="<<unsigned(surface)<<" loadedContacts="<<matching<<" peak="<<materialPeak<<'\n';
        if(matching<120)throw std::runtime_error("Native tyres did not receive the course material");
    }
    if(materialPeaks[3]>=materialPeaks[0]*.8f)throw std::runtime_error("Native sand resistance behaves like asphalt");
    std::cout<<"GT4 native player: acceleration, braking and landing on GT2 collision geometry; no GT4 course file\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
