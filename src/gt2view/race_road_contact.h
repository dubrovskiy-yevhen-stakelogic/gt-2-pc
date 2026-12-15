#pragma once
#include "gt2view/scene_assets.h"
#include "game/sim/race_sim.h"
#include "game/sim/contact_neighborhood.h"
#include <limits>

namespace gt2view {
inline float RaceRoadClearance(const sim::NativeCourse& course,uint16_t chunk,const std::array<float,3>& p, sim::ContactNeighborhood* nearby = nullptr) {
    sim::ContactQuery query{};query.chunkIndex=chunk;
    query.x=int32_t(std::lround(p[0]*65536.f));query.height=int32_t(std::lround(p[1]*65536.f));
    query.y=-int32_t(std::lround(p[2]*65536.f));
    if (nearby) nearby->Query(course.Surface(),query);
    else sim::QueryContact(course.Surface(),query);
    return query.surfaceHeight==INT32_MAX?std::numeric_limits<float>::infinity():p[1]-query.surfaceHeight/65536.f;
}
// Presentation-only surface queries. The simulation and its contact records
// remain authoritative and are never changed by replacement model fitting.
inline void FitRaceCarRoadContact(const SceneAssets& assets,int slot,const sim::NativeCourse& course,
                                 uint16_t chunk,float* world,std::array<std::array<float,16>,4>& wheels,const sim::CarBody* body=nullptr) {
    unsigned grounded=0;
    if (body && !body->airborne)
        for (size_t w=0;w<4;++w)
            if (!(body->wheels[w].contactFlags & 1)) grounded |= 1u << w;
    sim::ContactNeighborhood nearby;
    assets.FitCarRoadContact(slot,world,wheels,[&](const std::array<float,3>& p){
        return RaceRoadClearance(course,chunk,p,&nearby);
    },grounded);
}
inline void FitRaceCarRoadShadow(SceneAssets& assets,int slot,const sim::NativeCourse& course,uint16_t chunk,const float* ground) {
    sim::ContactNeighborhood nearby;
    assets.FitCarRoadShadow(slot,ground,[&](const auto& p){return RaceRoadClearance(course,chunk,p,&nearby);});
}
}
