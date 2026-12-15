#pragma once
#include "game/sim/car_setup.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace gt4::host {
// Translate the host race's configured car into the GT4 parameter input. The
// native four-wheel template supplies GT4 tyre curves and solver-only defaults;
// geometry, mass, engine, transmission, brakes and suspension come from GT2.
inline void BuildGt2VehicleParameters(uint8_t* out,const gt2::sim::CarParams& p,const gt2::sim::CarBody& b){
    if(p.torquePointCount<2 || p.torquePointCount>16 || p.weightKg<=0 || b.forwardGears<1 || b.forwardGears>7)
        throw std::runtime_error("Invalid GT2 vehicle parameters for native dynamics");
    const auto u8=[&](size_t at,int value){out[at]=uint8_t(std::clamp(value,0,255));};
    const auto u16=[&](size_t at,int value){const auto v=uint16_t(std::clamp(value,0,65535));std::memcpy(out+at,&v,2);};
    out[1]=out[2]=out[3]=out[5]=out[6]=0;
    out[7]=out[8]=100;
    u16(0x12,p.frontLength);u16(0x14,p.rearLength);u16(0x16,p.width);u16(0x18,p.height);
    u16(0x1a,p.wheelbase);u16(0x1c,p.frontTrack);u16(0x1e,p.rearTrack);u16(0x20,p.weightKg);
    u8(0x22,p.frontWeightPercent);out[0x23]=0;
    u8(0x24,std::max(1,int(p.yawInertiaCode)));u8(0x25,std::max(1,int(p.pitchInertiaCode)));
    u8(0x26,std::max(1,int(p.rollInertiaCode)));u8(0x28,p.steerLockDeg);u8(0x29,p.steerRateDeg);
    u16(0x40,int(std::lround(p.width*.001*p.height*.001*p.dragCoefficient100*100)));
    out[0x42]=100;out[0x43]=p.downforce[0];out[0x44]=p.downforce[1];out[0x4c]=0;
    u16(0xb8,p.engineInertia*10);u16(0xba,p.engineBrake*10);
    out[0xbc]=p.idleRpm10;u8(0xbd,b.revLimitRpm/100);out[0xbe]=p.upshiftRpm100;out[0xbf]=p.torquePointCount;
    std::memset(out+0xc0,0,24);std::memset(out+0xd8,0,48);
    for(unsigned i=0;i<p.torquePointCount;++i){out[0xc0+i]=p.torqueRpm100[i];u16(0xd8+2*i,p.torque[i]);}
    u16(0x108,p.torqueMultiplier1000 && p.torqueMultiplier1000<256?p.torqueMultiplier1000*10:p.torqueMultiplier1000);
    u16(0x10a,p.powerPercentTop);out[0x10c]=p.powerPercent;
    out[0x113]=p.turboBoostCap10;out[0x114]=p.turboModel[0];out[0x115]=p.turboModel[1];
    out[0x116]=p.turboSpoolRpm100;out[0x117]=p.turboSpoolRpm100Second;
    out[0x118]=p.turboBoost10;out[0x119]=p.turboBoost10Second;
    out[0x11a]=p.turboSpoolRate10;out[0x11b]=p.turboSpoolRate10Second;
    out[0x128]=p.driveType;out[0x129]=p.fourWheelType;out[0x12a]=p.centreSplitPercent;out[0x12b]=0;
    for(unsigned i=0;i<12;++i)u16(0x138+2*i,0);
    // Host setup has already resolved automatic gearbox tuning into these ratios.
    const int finalDrive=std::max(500,int(p.finalDrive));
    for(unsigned i=0;i<=b.forwardGears;++i)u16(0x138+2*i,int(std::lround(std::abs(b.gearRatio[i])*1000000./(4096.*finalDrive))));
    u16(0x150,finalDrive);u16(0x152,0);out[0x154]=out[0x156]=out[0x157]=out[0x158]=0;out[0x155]=b.forwardGears;
    out[0x160]=p.downshiftFloorRpm10;out[0x162]=p.clutchCode;
    out[0x178]=p.brakeFront;out[0x179]=p.brakeRear;out[0x17a]=p.handbrake;
    out[0x180]=p.steerLimitCount;
    std::memcpy(out+0x184,p.steerLimitXs,6);std::memcpy(out+0x18a,p.steerLimitYs,6);
    out[0x1b8]=0; // Driver aids are supplied by the host controls.
    out[0x1e2]=out[0x1e3]=0;out[0x1e4]=out[0x1e5]=100;
    for(unsigned axle=0;axle<2;++axle){
        const size_t sus=0x58+0x18*axle;
        std::memcpy(out+sus,p.suspension[axle],12);
        u8(sus,int(std::lround(b.suspension[axle].springRate/3920.)));
        u8(sus+2,std::max(1,int(p.suspension[axle][2])/100));
        u16(sus+14,0);out[sus+13]=0;
        out[0x88+axle]=axle?p.camberRear10:p.camberFront10;
        out[0x8a+axle]=p.rideHeightMm[axle];out[0x8c+axle]=100;
        out[0x8e + axle]=128;out[0x90+axle]=uint8_t(p.toeCode[axle]-128);
        out[0x92+axle]=p.bumpTravelMm[axle];out[0x94+axle]=p.droopTravelMm[axle];
        out[0x96+axle]=0;out[0x98+axle]=100;u16(0x9a+2*axle,0);
        u16(0x164+2*axle,p.axleInertiaCode[axle]*25);out[0x168+axle]=uint8_t(p.diffTypeCode[axle]);
        out[0x16a+axle]=p.diffInitialTorque[axle];out[0x16c+axle]=p.diffAccel[axle];out[0x16e + axle]=p.diffDecel[axle];
        u16(0x174+2*axle,p.wheelInertia[axle]*25);out[0x1a8+axle]=p.absGain[axle];
        const double radius=b.wheelRadius[axle]/4096.,rim=p.tyreWidthCode[axle]*.0127;
        const double width=std::max(.1,b.rimRadius[axle]/4096.);
        u8(0x1c8+axle,int(std::lround(width*200)));
        u8(0x1ca+axle,int(std::lround(rim*20/.0254)));
        u8(0x1cc+axle,int(std::lround(std::max(.01,radius-rim)/(width*.05))));
    }
}
}
