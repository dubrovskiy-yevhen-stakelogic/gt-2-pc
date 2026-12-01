#include "vehicle_arena.h"
#include "vehicle_awareness.h"
#include "game/physics/car_pairs.h"
#include <bit>
#include <cmath>
#include <cstring>
#include <iostream>
#include <chrono>
#include <fstream>
#include <memory>
#include <stdexcept>
int main(int argc,char** argv){try{
    if(argc==4 && std::string(argv[2])=="--courses"){
        std::ifstream list(argv[3]);if(!list)throw std::runtime_error("course list required");
        std::string course;int checked=0,failed=0;
        while(std::getline(list,course)){
            if(!course.empty() && course.back()=='\r')course.pop_back();
            if(course.empty())continue;
            try{
                gt4::host::VehicleArena run(argv[1]);run.LoadCourse(course);
                const auto car=run.Add("r32_skyline_gtr_v_93",true).car;run.PlaceAtOriginalGrid(0,0);
                for(int tick=0;tick<1800;++tick)run.Step(0,0,0,0);
                const auto g=run.Guest();const auto speed=std::bit_cast<float>(g.U32(car+0x640));
                if(!std::isfinite(speed) || std::abs(speed)<.1f)throw std::runtime_error("no forward motion at 30 seconds");
                std::cout<<"PASS "<<course<<" speed="<<speed<<std::endl;
            }catch(const std::exception& e){++failed;std::cout<<"FAIL "<<course<<": "<<e.what()<<std::endl;}
            ++checked;
        }
        std::cout<<"Courses checked="<<checked<<" failed="<<failed<<std::endl;
        return checked && !failed?0:1;
    }
    if(argc==4 && std::string(argv[2])=="--catalog"){
        std::ifstream list(argv[3]);if(!list)throw std::runtime_error("catalogue label list required");
        std::unique_ptr<gt4::host::VehicleArena> batch;std::string label;int tested=0,failed=0;
        while(std::getline(list,label)){
            if(!label.empty() && label.back()=='\r')label.pop_back();
            if(label.empty())continue;
            try{
                if(!batch || batch->Vehicles().size()==16){batch=std::make_unique<gt4::host::VehicleArena>(argv[1]);batch->LoadCourse("tsukuba");}
                const auto slot=batch->Vehicles().size();const auto car=batch->Add(label,true).car;batch->PlaceAtOriginalGrid(slot,0);
                for(int tick=0;tick<600;++tick)batch->Step(slot,0,0,0);
                const auto g=batch->Guest();
                if(std::abs(std::bit_cast<float>(g.U32(car+0x640)))<.1f)throw std::runtime_error("no forward motion");
            }catch(const std::exception& e){++failed;std::cout<<"FAIL "<<label<<": "<<e.what()<<std::endl;batch.reset();}
            if(++tested%32==0)std::cout<<"checked="<<tested<<" failed="<<failed<<std::endl;
        }
        std::cout<<"Catalogue checked="<<tested<<" failed="<<failed<<std::endl;
        return tested && !failed?0:1;
    }
    if(argc==5){
        gt4::host::VehicleArena run(argv[1]);run.LoadCourse(argv[2]);
        const auto car=run.Add(argv[3],true).car;run.PlaceAtOriginalGrid(0,0);
        const int seconds=std::stoi(argv[4]);
        if(seconds<1 || seconds>3600)throw std::runtime_error("seconds must be 1..3600");
        const auto g=run.Guest();
        const auto f=[&](uint32_t at){return std::bit_cast<float>(g.U32(car+at));};
        const float length=std::bit_cast<float>(g.U32(0x1600000+20));
        float previous=f(0x5a8),travel=0;int laps=0;
        const auto begin=std::chrono::steady_clock::now();
        for(int tick=0;tick<seconds*60;++tick){
            run.Step(0,0,0,0);const float distance=f(0x5a8);
            float delta=distance-previous;
            if(delta<-length*.5f){delta+=length;++laps;}
            else if(delta>length*.5f){delta-=length;--laps;}
            travel+=delta;previous=distance;
            if((tick+1)%3600==0)std::cout<<"seconds="<<(tick+1)/60<<" speed="<<f(0x640)<<" distance="<<distance<<" travel="<<travel<<" wraps="<<laps<<std::endl;
        }
        const double elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-begin).count();
        std::cout<<"course="<<argv[2]<<" car="<<argv[3]<<" nativeSeconds="<<seconds<<" hostSeconds="<<elapsed<<" travel="<<travel<<" length="<<length<<std::endl;
        if(travel<length)throw std::runtime_error("AI did not cover one course length");
        return 0;
    }
    if(argc!=2)throw std::runtime_error("native-data path required; or path course car seconds");
    gt4::host::VehicleArena arena(argv[1]);arena.LoadCourse("tsukuba");
    std::vector<std::vector<uint8_t>> saved;
    for(const auto& [label,key]:arena.Labels()){
        (void)key;const auto& car=arena.Add(label);const auto g=arena.Guest();
        const float mass=std::bit_cast<float>(g.U32(car.parameters+0x600+0x48));
        if(!std::isfinite(mass) || mass<=0)throw std::runtime_error("invalid original mass: "+label);
        for(size_t k=0;k<saved.size();++k)
            if(std::memcmp(saved[k].data(),g.At(arena.Vehicles()[k].parameters),saved[k].size()))throw std::runtime_error("earlier car parameters overwritten");
        arena.PlaceAtOriginalGrid(arena.Vehicles().size()-1,(arena.Vehicles().size()-1)%arena.OriginalGridSize());
        for(uint32_t at=0x104;at<=0x10c;at+=4)
            if(!std::isfinite(std::bit_cast<float>(g.U32(car.car+at))))throw std::runtime_error("nonfinite placed car");
        const auto entry=0x620478+84*g.U8(car.parameters+0x630);
        for(uint32_t wheel=0;wheel<g.U8(entry+1);++wheel)
            if(g.U8(car.car+1976+52*wheel+48)!=0)throw std::runtime_error("placed wheel missed original road: "+label);
        saved.emplace_back(g.At(car.parameters),g.At(car.parameters)+0x1800);
        std::cout<<"Native car "<<arena.Vehicles().size()<<": "<<label<<" mass="<<mass<<'\n';
        if(arena.Vehicles().size()==16)break;
    }
    // Compare the host-addressed awareness with the unmodified six-car pair pass.
    {
        const auto source=arena.Guest();const auto cond=arena.Vehicles()[0].conductor;
        std::vector<uint8_t> original(source.ram,source.ram+(32u<<20)),adapted(32u<<20);
        std::array<uint8_t,16384> spr{};
        gt4::game::physics::GuestRam ref{original.data(),spr.data()};
        std::array<uint32_t,6> addresses{};
        for(unsigned i=0;i<6;++i){
            addresses[i]=cond+0x6698+i*0x10a0;
            std::memcpy(ref.At(addresses[i]),source.At(arena.Vehicles()[i].car),0x10a0);
            ref.SetU8(addresses[i]+0x544,uint8_t(i));
        }
        ref.SetU32(cond+0xf8a0,6);
        for(unsigned scenario=0;scenario<32;++scenario){
            for(unsigned i=0;i<6;++i){
                const auto c=addresses[i];
                ref.SetU8(c+101,0xff);ref.SetU8(c+103,0xff);
                const float along=float((i*17+scenario*3)%31)-15;
                for(unsigned k=0;k<3;++k){
                    const float axis=std::bit_cast<float>(source.U32(arena.Vehicles()[0].car+0x110+4*k));
                    ref.SetU32(c+0x104+4*k,std::bit_cast<uint32_t>(axis*along));
                }
                ref.SetU32(c+0x5a8,std::bit_cast<uint32_t>(100.f+along));
                ref.SetU32(c+0x640,std::bit_cast<uint32_t>(float(10+i*3)));
                ref.SetU32(c+0x754,std::bit_cast<uint32_t>(float(10+i*3)));
            }
            adapted=original;
            gt4::game::physics::GuestRam host{adapted.data(),spr.data()};
            gt4::game::GuestBytes mem{&ref,[](const void* p,uint32_t a,uint32_t)->uint8_t*{
                return static_cast<const gt4::game::physics::GuestRam*>(p)->At(a);
            }};
            gt4::game::PhysCarPairs(mem,cond);
            gt4::host::UpdateVehicleAwareness(host,addresses);
            for(unsigned i=0;i<6;++i)
                if(std::memcmp(ref.At(addresses[i]),host.At(addresses[i]),0x10a0))throw std::runtime_error("host awareness differs from original six-car pass");
        }
        std::cout<<"32 six-car awareness scenarios: original/native host car states identical.\n";
    }
    // Slot 16 must be seen even though the original conductor has only six inline entries.
    {
        const auto g=arena.Guest();const auto first=arena.Vehicles()[0].car;
        std::vector<std::array<uint8_t,0x10a0>> copies(16);
        for(size_t i=0;i<16;++i){
            const auto c=arena.Vehicles()[i].car;std::memcpy(copies[i].data(),g.At(c),0x10a0);
            const float along=i==0?0.f:i==15?8.f:1000.f+float(i)*20;
            for(unsigned k=0;k<3;++k){
                const float axis=std::bit_cast<float>(g.U32(first+0x110+4*k));
                g.SetU32(c+0x104+4*k,std::bit_cast<uint32_t>(axis*along));
            }
            g.SetU32(c+0x5a8,std::bit_cast<uint32_t>(100.f+along));
            g.SetU32(c+0x754,std::bit_cast<uint32_t>(i==0?20.f:5.f));
        }
        arena.UpdateAwareness();
        if(g.U8(first+103)!=15)throw std::runtime_error("AI did not perceive slot 16");
        std::cout<<"Host awareness: slot 1 sees slot 16 as its nearest forward target.\n";
        for(size_t i=0;i<16;++i)std::memcpy(g.At(arena.Vehicles()[i].car),copies[i].data(),0x10a0);
    }
    const auto start=std::bit_cast<float>(arena.Guest().U32(arena.Vehicles()[0].car+0x104));
    for(int frame=0;frame<120;++frame)for(size_t i=0;i<16;++i)arena.Step(i,0,1,0);
    const auto car=arena.Vehicles()[0].car;const auto g=arena.Guest();
    std::cout<<"After 120 native ticks: x "<<start<<" -> "<<std::bit_cast<float>(g.U32(car+0x104))
             <<" speed="<<std::bit_cast<float>(g.U32(car+0x640))<<" throttle="<<std::bit_cast<float>(g.U32(car+0x58c))<<" rpm="<<g.S16(car+0x5fe)<<" gear="<<unsigned(g.U8(car+0x624))<<'\n';
    if(std::abs(std::bit_cast<float>(g.U32(car+0x640)))<0.1f)throw std::runtime_error("native car did not accelerate");
    const auto fast=std::abs(std::bit_cast<float>(g.U32(car+0x640)));
    for(int frame=0;frame<120;++frame)arena.Step(0,0,0,1);
    if(std::abs(std::bit_cast<float>(g.U32(car+0x640)))>=fast)throw std::runtime_error("native brake failed to reduce speed");
    {
        gt4::host::VehicleArena driver(argv[1]);driver.LoadCourse("tsukuba");
        const auto dc=driver.Add(arena.Vehicles()[0].label).car;driver.PlaceAtOriginalGrid(0,0);
        gt4::host::VehicleArena::Controls input;input.reverse=true;
        for(int tick=0;tick<180;++tick)driver.Step(0,input);
        const auto dg=driver.Guest();
        if(std::bit_cast<float>(dg.U32(dc+0x640))>=-.1f || dg.U8(dc+0x624)!=0)throw std::runtime_error("native reverse control failed");
        driver.PlaceAtOriginalGrid(0,0);input={};input.throttle=1;input.manual=true;
        for(int tick=0;tick<120;++tick)driver.Step(0,input);
        input.shift=1;driver.Step(0,input);input.shift=0;
        for(int tick=0;tick<30;++tick)driver.Step(0,input);
        if(dg.U8(dc+0x624)!=2)throw std::runtime_error("native manual upshift failed");
        input.handbrake=1;driver.Step(0,input);
        if(std::bit_cast<float>(dg.U32(dc+0x594))<=0)throw std::runtime_error("native handbrake failed");
        std::cout<<"Human controls: reverse, manual upshift and handbrake passed.\n";
    }
    gt4::host::VehicleArena aiArena(argv[1]);aiArena.LoadCourse("tsukuba");
    const auto aiCar=aiArena.Add(arena.Vehicles()[0].label,true).car;aiArena.PlaceAtOriginalGrid(0,0);
    for(int frame=0;frame<1800;++frame)aiArena.Step(0,0,0,0);
    const auto ag=aiArena.Guest();std::cout<<"AI after 30s: speed="<<std::bit_cast<float>(ag.U32(aiCar+0x640))
        <<" distance="<<std::bit_cast<float>(ag.U32(aiCar+0x5a8))<<" throttle="<<std::bit_cast<float>(ag.U32(aiCar+0x58c))<<'\n';
    if(std::abs(std::bit_cast<float>(ag.U32(aiCar+0x640)))<1)throw std::runtime_error("native AI did not drive");
    bool refused=false;try{arena.Add(arena.Labels().begin()->first);}catch(const std::runtime_error&){refused=true;}
    if(!refused)throw std::runtime_error("seventeenth vehicle accepted");
    std::cout<<"16 native car parameter states initialized from owned disc; no prior-state overwrite. Not full race acceptance.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
