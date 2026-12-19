#pragma once
#include "gt2view/visual_damage.h"

namespace gt2view {
struct LampFit {
    float offset=.61f, height=.55f, nose=1.85f;

    // Both mesh formats use metres with -Z at the nose. Fit once at upload time.
    static LampFit From(std::span<const SceneVertex> vertices) {
        float front=0, width=0, roof=0;
        for (const auto& v : vertices) {
            if (v.pos[1]<.12f || v.pos[1]>2.5f || std::abs(v.pos[0])>1.3f) continue;
            if (v.pos[2]<0) width=std::max(width,std::abs(v.pos[0]));
            front=std::max(front,-v.pos[2]);
            roof=std::max(roof,v.pos[1]);
        }
        if (front<1 || front>3.8f || width<.45f) return {};
        LampFit fit{std::clamp(width*.68f,.42f,.83f),std::clamp(roof*.42f,.4f,.8f),front};
        float best=100;
        for (const auto& v : vertices) {
            const float back=front+v.pos[2];
            if (back<0 || back>.48f || std::abs(v.pos[1]-fit.height)>.18f) continue;
            const float score=back+std::abs(std::abs(v.pos[0])-fit.offset)*2+std::abs(v.pos[1]-fit.height);
            if (score<best) { best=score; fit.nose=-v.pos[2]; }
        }
        fit.nose+=.035f;
        return fit;
    }
    int Mask(const gt2::VisualDamage* damage) const {
        int mask=3;
        if (damage) for(int i=0;i<2;++i) {
            const float x=i ? offset : -offset;
            float p[]{x,height,-nose};
            damage->Displace(p);
            const float dx=p[0]-x, dy=p[1]-height, dz=p[2]+nose;
            if (dx*dx+dy*dy+dz*dz>.055f*.055f) mask &= ~(1<<i);
        }
        return mask;
    }
};

// Project the nearest four cars into the light's frame. The shader tests each
// lamp-to-surface segment against their silhouettes, including across bends.
inline void AddLampBlocker(HeadlightFrame& frame,const float* m,const float* car) {
    auto axis=[&](int j) {
        float v=0;
        for(int i=0;i<3;++i) v+=(car[12+i]-m[12+i])*m[j+i];
        return v;
    };
    float z=-axis(8)-frame.lamps[2], x=axis(0);
    if(z<.25f || z>=62 || std::abs(x)>3+.55f*z) return;
    const float sideways=std::abs(car[8]*m[0]+car[9]*m[1]+car[10]*m[2]);
    std::array<float,4> b{x,axis(4),z,.85f+sideways*1.35f};
    for(auto& next : frame.blockers) {
        if(!next[2]) { next=b; return; }
        if(next[2]>b[2]) std::swap(next,b);
    }
}

// Cover the damaged lens with a faceted, dark reflector. Keep it attached
// to the dent when the underlying mesh also deforms.
inline std::vector<SceneVertex> BrokenLenses(const LampFit& fit,int mask,const gt2::VisualDamage* dents) {
    std::vector<SceneVertex> vertices;
    for (int i=0;i<2;++i) {
        if(mask&(1<<i)) continue;
        auto point=[&](int j,float brightness) {
            SceneVertex v{};
            const float a=(j%12)*6.2831853f/12;
            const float radius=j<0?0.f:(j%3==0?.83f:1.f);
            v.pos[0]=(i?fit.offset:-fit.offset)+.151f*radius*std::cos(a);
            v.pos[1]=fit.height+.068f*radius*std::sin(a);
            v.pos[2]=-fit.nose-.012f;
            if(dents) dents->Displace(v.pos);
            std::fill_n(v.color,3,brightness);
            return v;
        };
        for (int j=0;j<12;++j) {
            vertices.push_back(point(-1,.012f));
            vertices.push_back(point(j,j%3==0?.28f:.06f));
            vertices.push_back(point(j+1,.035f));
        }
    }
    return vertices;
}

constexpr int kLampSegments=10, kLampLayers=5;
constexpr uint32_t kLampVertexBudget=2*kLampSegments*(6+6*kLampLayers);

// Nested light cones accumulate more scattering towards their axis. Additive
// triangles test the same depth buffer as smoke and never write depth.
inline std::vector<SceneVertex> LampGeometry(const HeadlightFrame& frame,bool glow,bool volume) {
    std::vector<SceneVertex> out;
    constexpr int segments=kLampSegments, layers=kLampLayers;
    out.reserve(2*segments*((glow?6:0)+(volume?6*layers:0)));
    for(int i=0;i<2;++i) {
        if(!(int(frame.lamps[3]) & (1<<i))) continue;
        const float side=i?1.f:-1.f, x=side*frame.lamps[0];
        auto vertex=[&](int j,float r,float z,float power,float squash) {
            const float a=(j%segments)*6.2831853f/segments;
            SceneVertex v{};
            v.pos[0]=x+side*.064f*z+r*std::cos(a);
            v.pos[1]=frame.lamps[1]-.024f*z+r*squash*std::sin(a);
            v.pos[2]=-frame.lamps[2]-z;
            v.color[0]=power; v.color[1]=power*.94f; v.color[2]=power*.8f;
            return v;
        };
        if(glow) for(int j=0;j<segments;++j) {
            for(float r : {.165f,.46f}) {
                const bool core=r<.2f;
                out.push_back(vertex(j,0,.045f,core?1.55f:.36f,1));
                for (int k : {j,j+1}) out.push_back(vertex(k,r,.015f,0,core?.49f:.8f));
            }
        }
        if(!volume) continue;
        float length=24;
        for(const auto& blocker:frame.blockers) {
            if(blocker[2]<=0 || blocker[2]>=length) break;
            if(std::abs(blocker[0]-x-side*.064f*blocker[2])<blocker[3] &&
               std::abs(blocker[1])<.8f) length=std::max(.1f,blocker[2]-1.7f);
        }
        for(int layer=1;layer<=layers;++layer) {
            const float t=float(layer)/layers;
            auto ring=[&](int j,bool end) {
                const float z=end?length:.04f;
                return vertex(j,(.15f+.215f*z)*t,z,end?0.f:.027f*(1.2f-t),.44f);
            };
            for(int j=0;j<segments;++j) {
                auto a=ring(j,false), b=ring(j+1,false), c=ring(j,true), d=ring(j+1,true);
                out.insert(out.end(),{a,b,c,b,d,c});
            }
        }
    }
    return out;
}
} // namespace gt2view
