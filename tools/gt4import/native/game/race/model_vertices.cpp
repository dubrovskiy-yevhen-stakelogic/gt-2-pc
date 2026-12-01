#include "game/race/model_vertices.h"
#include "ee/fpu.h"
#include <stdexcept>

namespace gt4::game::race {
namespace {
uint32_t Add(uint32_t a,uint32_t b) { return ee::FpuAdd(a,b,nullptr); }
uint32_t Sub(uint32_t a,uint32_t b) { return ee::FpuSub(a,b,nullptr); }
uint32_t Mul(uint32_t a,uint32_t b) { return ee::FpuMul(a,b,nullptr); }
uint32_t Div(uint32_t a,uint32_t b) { return ee::FpuDiv(a,b,nullptr); }
uint32_t Sqrt(uint32_t a) { return ee::FpuSqrt(a,nullptr); }
}
bool MeasureModelWheel(const GuestRam& r, uint32_t model, uint32_t wheel, std::array<uint32_t,3>& d) {
    if (wheel>3) throw std::logic_error("Wheel index out of range");
    const uint32_t mesh=r.U32(model+0x2c+(wheel/2)*4);
    if (!mesh) return false;
    uint32_t width=0, small=0x42c80000, large=0;
    for(uint32_t i=0;i<r.U16(mesh+0x18);++i) {
        ModelVertexCursor cursor; cursor.Init(r,r.U32(r.U32(mesh+0x3c)+i*4),1);
        while(!cursor.Done()) {
            const auto* v=cursor.Edit();
            const uint32_t radius=Add(Mul(v[1],v[1]),Mul(v[2],v[2]));
            if (!ee::FpuLe(radius,large)) large=radius;
            const uint32_t x=ee::FpuLt(v[0],0) ? ee::FpuNeg(v[0]) : v[0];
            if (ee::FpuLt(width,x)) width=x;
            if (ee::FpuLt(radius,small)) small=radius;
            cursor.Next(r);
        }
    }
    d={Sqrt(small),Sqrt(large),width};
    return true;
}
void ModelBounds(const GuestRam& r,uint32_t record,const std::array<uint32_t,3>& low,const std::array<uint32_t,3>& high) {
    const uint32_t vertices=r.U32(record+4);
    if (r.U8(record+1)!=8 || !vertices) return;
    uint32_t at=vertices;
    for(uint32_t x=0;x<2;++x) for(uint32_t y=0;y<2;++y) for(uint32_t z=0;z<2;++z) {
        r.W32(at,x ? low[0]:high[0]); r.W32(at+4,y ? low[1]:high[1]); r.W32(at+8,z ? low[2]:high[2]); at+=12;
    }
    uint32_t squared=0;
    for(uint32_t i=0;i<3;++i) {
        const uint32_t center=Mul(Add(low[i],high[i]),0x3f000000);
        r.W32(record+12+i*4,center);
        const uint32_t extent=Sub(high[i],center);
        squared=Add(squared,Mul(extent,extent));
    }
    r.W32(record+8,Sqrt(squared));
}
void ScaleModelWheel(const GuestRam& r,uint32_t model,uint32_t wheel,uint32_t width,uint32_t radius,
                    uint32_t inner,std::array<uint32_t,3>& d) {
    if(wheel>3) throw std::logic_error("Wheel index out of range");
    const uint32_t mesh=r.U32(model+0x2c+(wheel/2)*4);
    if(!mesh) return;
    const uint32_t originalInner=d[0], inverse=Div(0x3f800000,Sub(radius,inner));
    const uint32_t span=Sub(d[1],originalInner);
    inner=Mul(inner,inverse); width=Mul(width,inverse); radius=Mul(radius,inverse);
    if(ee::FpuEq(span,0)) return;
    const uint32_t baseRadius=Sub(radius,inner), radialScale=Div(inner,span), widthScale=Div(width,d[2]);
    std::array<uint32_t,3> low{},high{};
    for(uint32_t i=0;i<r.U16(mesh+0x18);++i) {
        ModelVertexCursor cursor; cursor.Init(r,r.U32(r.U32(mesh+0x3c)+i*4),1);
        while(!cursor.Done()) {
            auto* v=cursor.Edit(); const uint32_t y=v[1],z=v[2];
            const uint32_t distance=Sqrt(Add(Mul(y,y),Mul(z,z)));
            v[0]=Mul(v[0],widthScale);
            const uint32_t factor=Div(Add(Mul(Sub(distance,originalInner),radialScale),baseRadius),distance);
            v[2]=Mul(z,factor); v[1]=Mul(y,factor);
            for(uint32_t k=0;k<3;++k) { if(ee::FpuLt(v[k],low[k])) low[k]=v[k]; if(ee::FpuLt(high[k],v[k])) high[k]=v[k]; }
            cursor.Next(r);
        }
    }
    d={baseRadius,radius,width};
    if(r.U16(mesh+0x16)>1) { ModelBounds(r,r.U32(mesh+0x38),low,high); ModelBounds(r,r.U32(mesh+0x38)+0x28,low,high); }
}
void FitModelWheel(const GuestRam& r,uint32_t model,uint32_t wheel,uint32_t width,uint32_t radius,uint32_t inner) {
    std::array<uint32_t,3> dimensions{};
    if(!(wheel&1) && MeasureModelWheel(r,model,wheel,dimensions)) ScaleModelWheel(r,model,wheel,width,radius,inner,dimensions);
}
void ModelVertexCursor::Init(const GuestRam& r, uint32_t mesh, uint32_t kind) {
    words[0] = kind; words[1] = mesh; words[2] = 0xffffffff;
    words[14] = 1; words[16] = 0;
    words[3] = words[4] = words[5] = words[15] = 0;
    Next(r);
}
bool ModelVertexCursor::Next(const GuestRam& r) {
    auto& w = words;
    constexpr uint32_t width[] = {4,2,1,2};
    if (static_cast<int32_t>(w[5]) > 0) {
        if (w[7] > 3 || w[8] > 4) throw std::logic_error("Invalid MDLS vertex cursor format");
        if (w[15]) {
            for (uint32_t i = 0; i < w[8] && w[7] != 3; ++i) {
                if (w[7] == 0) r.W32(w[4] + i*4, w[10+i]);
                else if (w[7] == 1) r.W16(w[4] + i*2, static_cast<uint16_t>(w[10+i]));
                else r.W8(w[4] + i, static_cast<uint8_t>(w[10+i]));
            }
            if (w[7] == 3) {
                // Original packs this format to a boolean rather than reconstructing RGBA5.
                const bool any = ((w[13] >> 7) & 0x1ffff) || ((w[12] >> 3) & 0x3fffff) ||
                                 ((w[11] >> 3) & 0x7ffffff) || (w[10] >> 3);
                r.W16(w[4], static_cast<uint16_t>(any));
            }
        }
        --w[5]; w[15] = 0; w[4] += width[w[7]] * w[8];
    }
    const auto read = [&]() {
        if (w[7] == 3) {
            const uint32_t value = r.U16(w[4]);
            w[13] = value >> 15; w[10] = value & 31; w[11] = (value >> 5) & 31; w[12] = (value >> 10) & 31;
        } else {
            for (uint32_t i = 0; i < w[8]; ++i) {
                if (w[7] == 0) w[10+i] = r.U32(w[4] + i*4);
                else if (w[7] == 1) w[10+i] = w[9] ? static_cast<uint32_t>(r.S16(w[4]+i*2)) : r.U16(w[4]+i*2);
                else w[10+i] = w[9] ? static_cast<uint32_t>(r.S8(w[4]+i)) : r.U8(w[4]+i);
            }
        }
        return true;
    };
    for (uint32_t guard = 0; guard < 100000; ++guard) {
        if (w[4] >= w[3]) {
            ++w[2];
            if (static_cast<int32_t>(w[2]) >= r.U16(w[1] + 10)) { w[16] = 1; return false; }
            const uint32_t record = w[1] + w[2]*8;
            w[4] = r.U32(record+16); w[5] = 0; w[3] = w[4] + r.U16(record+20)*16;
        }
        if (static_cast<int32_t>(w[5]) > 0) return read();
        w[4] = (w[4]+3)&~3u;
        const uint32_t immediate = r.U16(w[4]), count = r.U8(w[4]+2), command = r.U8(w[4]+3);
        w[4] += 4;
        const uint32_t op = command & 127;
        if ((command&0x60)==0x60) {
            const uint32_t address = immediate&0x1ff;
            w[9] = ((immediate>>14)^1)&1;
            w[7] = command&3; w[8] = ((op>>2)&3)+1; w[5] = count;
            w[6] = address == 0 ? 1 : address == 0x40 ? ((op&0x10) ? 4 : 5) : address == 0x80 ? (w[14] ? 2 : 3) : 5;
            if (w[6] != 5 && (!w[0] || w[6] == w[0])) return read();
            w[5] = 0; w[4] += width[w[7]] * count * w[8];
        } else {
            w[5] = 0;
            switch(op) {
            case 0: case 1: case 2: case 3: case 4: case 5: case 6: case 7:
            case 0x10: case 0x11: case 0x13: case 0x14: case 0x15: break;
            case 0x20: w[4] += 4; break;
            case 0x30: case 0x31: w[4] += 16; break;
            default: w[16] = 1; return false;
            }
        }
    }
    throw std::logic_error("MDLS vertex cursor packet limit exceeded");
}
}
