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
        fit.nose+=.008f;
        return fit;
    }
    // Check the displaced exterior uploaded to the renderer. Duplicate triangle
    // corners must not turn one displaced vertex into a crushed lamp housing.
    int Mask(std::span<const SceneVertex> original, std::span<const SceneVertex> deformed) const {
        constexpr float crush=.12f, span=.08f;
        float left[2]{1,1}, right[2]{-1,-1};
        int mask=3;
        for (size_t j=0;j<std::min(original.size(),deformed.size()) && mask;++j) {
            const auto* p=original[j].pos;
            const int side=p[0]>0;
            if (!(mask & (1<<side)) || std::abs(p[2]+nose)>.26f ||
                std::abs(p[1]-height)>.16f || std::abs(std::abs(p[0])-offset)>.23f) continue;
            const auto* q=deformed[j].pos;
            const float dx=q[0]-p[0], dy=q[1]-p[1], dz=q[2]-p[2];
            if (dx*dx+dy*dy+dz*dz<crush*crush) continue;
            left[side]=std::min(left[side],p[0]);
            right[side]=std::max(right[side],p[0]);
            if (right[side]-left[side]>=span) mask &= ~(1<<side);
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

struct BeamDetail {
    int segments, layers, sections;
    constexpr int Vertices() const { return 2*segments*layers*sections*6; }
};
constexpr BeamDetail kBeamDetails[] = {{10,5,1}, {16,10,2}, {24,16,3}};
constexpr int kHaloSegments = 10;
constexpr uint32_t kLampVertexBudget = 6*kHaloSegments + kBeamDetails[2].Vertices();

// Nested light cones accumulate more scattering towards their axis. Additive
// triangles test the same depth buffer as smoke and never write depth.
inline std::vector<SceneVertex> LampGeometry(const HeadlightFrame& frame,bool glow,bool volume,int quality=0) {
    std::vector<SceneVertex> out;
    const auto detail=kBeamDetails[std::clamp(quality,0,2)];
    int segments=kHaloSegments;
    out.reserve((glow?6*kHaloSegments:0)+(volume?detail.Vertices():0));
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
        // The body supplies the bright lens. Keep the diffuse halo in the
        // same plane so oblique views never expose a separate white disc.
        segments=kHaloSegments;
        if(glow) for(int j=0;j<segments;++j) {
            out.push_back(vertex(j,0,0,.18f,1));
            for (int k : {j,j+1}) out.push_back(vertex(k,.34f,0,0,.72f));
        }
        if(!volume) continue;
        float length=24;
        for(const auto& blocker:frame.blockers) {
            if(blocker[2]<=0 || blocker[2]>=length) break;
            if(std::abs(blocker[0]-x-side*.064f*blocker[2])<blocker[3] &&
               std::abs(blocker[1])<.8f) length=std::max(.1f,blocker[2]-1.7f);
        }
        segments=detail.segments;
        // Normalize the shell weights so increasing detail does not amplify the light.
        const bool standard=detail.sections==1;
        for(int layer=1;layer<=detail.layers;++layer) {
            const float t=float(layer)/detail.layers;
            const float weight=standard ? .027f*(1.2f-t) : (.105f/detail.layers)*(1.f-t*t)*(1.45f-.8f*t);
            for(int section=0;section<detail.sections;++section) {
                auto ring=[&](int j,int step) {
                    const float u=float(step)/detail.sections;
                    const float z=length*u*u;
                    const float fade=standard ? 1-u : (1-u*u)/(1+.16f*z);
                    const float radius=standard ? .15f+.215f*z : .12f+.19f*z;
                    return vertex(j,radius*t,z,weight*fade,standard?.44f:.38f);
                };
                auto a=ring(0,section), c=ring(0,section+1);
                for(int j=1;j<=segments;++j) {
                    auto b=ring(j,section), d=ring(j,section+1);
                    out.insert(out.end(),{a,b,c,b,d,c});
                    a=b; c=d;
                }
            }
        }
    }
    return out;
}
} // namespace gt2view
