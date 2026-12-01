#include "race_bridge.h"
#include "game/race/dynamics.h"
#include "game/physics/motion.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace gt4::host {
namespace {
constexpr float Angle=4096.f/6.2831853071795864769f;
int32_t Fixed(float f){
    const double v=std::round(double(f)*4096.0);
    if(!std::isfinite(v) || v<std::numeric_limits<int32_t>::min() || v>std::numeric_limits<int32_t>::max())throw std::runtime_error("GT4 motion outside GT2 coordinates");
    return int32_t(v);
}
int16_t AngleOf(float f){return int16_t(std::lround(std::remainder(f,6.2831853071795864769f)*Angle));}
float Read(const game::physics::GuestRam& g,uint32_t p){return std::bit_cast<float>(g.U32(p));}
void Write(const game::physics::GuestRam& g,uint32_t p,float f){if(!std::isfinite(f))throw std::runtime_error("Nonfinite host car state");g.SetU32(p,std::bit_cast<uint32_t>(f));}
float Pedal(uint16_t value,bool analog){return analog?std::clamp(float(value)/4096.f,0.f,1.f):float(value!=0);}
}
RaceBridge::RaceBridge(const std::filesystem::path& data,const std::string& course,gt2::sim::RaceSim& race,std::span<const std::string> labels):arena_(data){
    if(labels.size()!=race.CarCount())throw std::runtime_error("GT4 adapter needs one identity per race entry");
    const auto first=std::find_if(labels.begin(),labels.end(),[](const auto& s){return !s.empty();});
    if(first==labels.end())throw std::runtime_error("GT4 adapter has no native cars");
    arena_.LoadCourse(course);owned_.reserve(labels.size());
    for(size_t i=0;i<labels.size();++i){
        const auto& b=race.CarAt(i).body;const bool own=!labels[i].empty();owned_.push_back(own);
        arena_.Add(own?labels[i]:*first,own && b.controlClass!=0);
        arena_.Place(i,b.position[0]/4096.f,b.position[2]/4096.f,-b.position[1]/4096.f,b.heading/Angle);
        // Host grid coordinates already identify the car origin; compensate the
        // original setup's grid nose adjustment without running its reset again.
        Observe(i,b,!own);
    }
}
void RaceBridge::Observe(size_t slot,const gt2::sim::CarBody& b,bool dimensions){
    const auto g=arena_.Guest();const auto car=arena_.Vehicles()[slot].car;
    for(unsigned k=0;k<3;++k){
        Write(g,car+0x104+4*k,b.position[k]/4096.f);
        Write(g,car+0x134+4*k,b.visualPosition[k]/4096.f);
        Write(g,car+0x648+4*k,b.velocity[k]/4096.f);
        for(unsigned row=0;row<3;++row){
            Write(g,car+0x110+12*row+4*k,b.basis[row][k]/4096.f);
            Write(g,car+0x140+12*row+4*k,b.visualBasis[row][k]/4096.f);
        }
    }
    Write(g,car+0x674,b.heading/Angle);Write(g,car+0x640,b.forwardSpeed/4096.f);
    Write(g,car+0x644,b.lateralSpeed/4096.f);Write(g,car+0x754,b.forwardSpeed/4096.f);
    Write(g,car+0x5a8,b.courseDistance/65536.f);
    if(dimensions){
        const auto spec=g.U32(car+16);
        Write(g,spec,b.frontExtent/4096.f);Write(g,spec+4,b.rearExtent/4096.f);
        Write(g,spec+8,b.width/4096.f);Write(g,spec+12,b.height/4096.f);
    }
}
void RaceBridge::Publish(size_t slot,gt2::sim::CarBody& b,bool pose){
    const auto g=arena_.Guest();const auto car=arena_.Vehicles()[slot].car;
    for(unsigned k=0;k<3;++k){
        b.velocity[k]=Fixed(Read(g,car+0x648+4*k));
        if(pose){
            b.position[k]=Fixed(Read(g,car+0x104+4*k));
            b.visualPosition[k]=Fixed(Read(g,car+0x134+4*k));
            for(unsigned row=0;row<3;++row){
                b.basis[row][k]=int16_t(std::clamp(Fixed(Read(g,car+0x110+12*row+4*k)),-4096,4096));
                b.visualBasis[row][k]=int16_t(std::clamp(Fixed(Read(g,car+0x140+12*row+4*k)),-4096,4096));
            }
        }
    }
    b.forwardSpeed=Fixed(Read(g,car+0x640));b.lateralSpeed=Fixed(Read(g,car+0x644));
    b.speedReadout=uint16_t(std::min<int64_t>(65535,(std::abs(int64_t(b.forwardSpeed))*0xDFBDD)>>24));
    b.maxSpeedReadout=std::max(b.maxSpeedReadout,b.speedReadout);
    b.engineRpm=g.S16(car+0x5fe);b.engineSpeed=int32_t(b.engineRpm)*4096/60;b.gear=g.U8(car+0x624);
    b.throttle=int16_t(std::clamp(Fixed(Read(g,car+0x58c)),0,4096));
    b.brake=int16_t(std::clamp(Fixed(Read(g,car+0x590)),0,4096));
    b.handbrake=int16_t(std::clamp(Fixed(Read(g,car+0x594)),0,4096));
    b.steerAngle=AngleOf(Read(g,car+0x56c));b.steerInput=int8_t(g.U8(car+0x564));
    b.yawRate=int32_t(std::lround(Read(g,car+0x680)*Angle*128.f));
    if(pose){b.heading=AngleOf(Read(g,car+0x674));b.pitch=AngleOf(Read(g,car+0x66c));b.roll=AngleOf(Read(g,car+0x670));}
}
void RaceBridge::Advance(std::span<gt2::sim::Car> cars,const gt2::sim::PadRecord* pads,bool held,int32_t (*deltas)[4]){
    if(cars.size()!=owned_.size())throw std::runtime_error("GT4 race size changed without rebuilding adapter");
    for(size_t i=0;i<cars.size();++i)if(!owned_[i])Observe(i,cars[i].body,true);
    if(!held)for(unsigned tick=0;tick<2;++tick){
        arena_.UpdateAwareness();
        for(size_t i=0;i<cars.size();++i)if(owned_[i]){
            const auto& p=pads[i];
            const float steer=p.flags&1?std::clamp(p.steer/4096.f,-1.f,1.f):p.steer>0?1.f:p.steer<0?-1.f:0.f;
            VehicleArena::Controls controls;
            controls.steer=steer;controls.throttle=Pedal(p.throttle,(p.flags&2)!=0);controls.brake=Pedal(p.brake,(p.flags&4)!=0);
            controls.handbrake=float(p.handbrake!=0);controls.reverse=p.reverse!=0;controls.manual=cars[i].body.transmissionMode==1;
            controls.autopilot=cars[i].body.controlClass==0 && cars[i].body.raceState!=0 && cars[i].body.penaltyFrames==0;
            controls.shift=tick==0?p.shift:0;arena_.Step(i,controls);
        }
    }
    const auto g=arena_.Guest();
    for(size_t i=0;i<cars.size();++i)if(owned_[i]){
        auto& b=cars[i].body;const auto car=arena_.Vehicles()[i].car;
        for(unsigned k=0;k<3;++k)deltas[i][k]=held?0:Fixed(Read(g,car+0x104+4*k))-b.position[k];
        const int heading=AngleOf(Read(g,car+0x674));
        deltas[i][3]=held?0:((heading-int(b.heading)+2048)&4095)-2048;
        Publish(i,b,false);
    }
}
void RaceBridge::AfterContacts(std::span<gt2::sim::Car> cars,bool held){
    for(size_t i=0;i<cars.size();++i)if(owned_[i]){
        auto& b=cars[i].body;
        if(!held && b.contactFlags)Observe(i,b,false);
        Publish(i,b,true);
    }
}
}
