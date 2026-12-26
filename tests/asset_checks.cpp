#include "gt2formats/car_model.h"
#include "cockpit_fit_checks.h"
#include "cockpit_camera_checks.h"
#include "backdrop_order_checks.h"
#include "course_wall_visibility_checks.h"
#include "window_mask_audit.h"
#include "cockpit_body_checks.h"
#include "cockpit_window_checks.h"
#include "side_mirror_checks.h"
#include "cockpit_structure_checks.h"
#include "gt2export/car_mesh.h"
#include "gt2view/scenery_visibility.h"
#include "gt2view/course_texture_seams.h"
#include "gt2formats/psx_vram.h"
#include "gt2view/scenery_replacements.h"
#include "gt2view/scenery_road_cut.h"
#include "gt2vfs/gtfs.h"
#include "game/audio/music_player.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace {
size_t checks = 0;
void Require(bool ok, const std::string& message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}
void Fixtures() {
    CourseWallVisibilityChecks(Require);
    SideMirrorChecks(Require);
    CockpitStructureChecks(Require);
    {
        gt2::Track t;t.chunks.resize(1);t.uvTable.resize(1);auto& road=t.chunks[0].road;
        road.vertices={{-640,-640,0},{-640,640,0},{640,640,0},{640,-640,0}};
        gt2::TrackPolygon p;p.primCode=0x2c;p.vertex={0,1,2,3};road.polygons.push_back(p);for(auto& cell:t.chunks[0].surfaceGrid.cells)cell={0};
        auto& grid=t.chunks[0].surfaceGrid;grid.originX=grid.originZ=-1024;grid.shiftX=grid.shiftZ=9;
        auto& uv=t.uvTable[0];uv.nearSet.tpage=256;uv.nearSet.u={0,0,31,31};uv.nearSet.v={0,31,31,0};uv.farSet=uv.nearSet;
        gt2::TrackSceneryModel m;m.scaleExponent=22;m.vertices={{-960,32,960},{-960,32,-960},{960,32,-960},{960,32,960}};
        gt2::TrackSceneryPolygon q;q.primCode=0x2c;q.vertex={0,1,2,3};q.sortFarthest=true;q.tpage=uv.nearSet.tpage;q.u=uv.nearSet.u;q.v=uv.nearSet.v;m.polygons.push_back(q);
        gt2::TrackSceneryInstance inst;inst.scale={4096,4096,4096};
        auto area=[](const auto& vs){double sum=0;for(size_t i=0;i<vs.size();i+=3){const auto& a=vs[i].position;const auto& b=vs[i+1].position;const auto& c=vs[i+2].position;sum+=std::abs((b[0]-a[0])*(c[2]-a[2])-(b[2]-a[2])*(c[0]-a[0]))*.5;}return sum;};
        const auto clipped=gt2view::SceneryRoadCut(t).Cut(inst,m,0);
        Require(clipped.chunks==std::vector<uint16_t>{0},"road overlap has an explicit detailed-chunk dependency");
        Require(std::abs(area(clipped.vertices)-500)<.001,"clipping removes only road overlap and preserves surrounding hills");
        auto hillside=m;hillside.vertices[0].y=hillside.vertices[1].y=1200;
        Require(gt2view::SceneryRoadCut(t).Cut(inst,hillside,0).chunks.empty(),
            "a steep hillside that only crosses the road in plan is retained");
        // Even a millimetre-scale raised copy wins a floating-point depth test.
        // Exercise a fixed-point instance offset instead of rounding to model units.
        auto close=m;for(auto& v:close.vertices)v.y=0;
        auto raised=inst;raised.position[1]=131;
        const auto closeCut=gt2view::SceneryRoadCut(t).Cut(raised,close,0);
        Require(closeCut.chunks==std::vector<uint16_t>{0} && std::abs(area(closeCut.vertices)-500)<.001,
            "two-millimetre raised asphalt copy cannot occlude the detailed road");
        m.polygons[0].clut=1;
        Require(gt2view::SceneryRoadCut(t).Cut(inst,m,0).chunks.empty(),"independent overhead material is retained");
        auto remote=close;
        remote.polygons[0].clut=1;
        for(auto& v:remote.vertices)v.x-=19200;
        auto farOrigin=inst;
        farOrigin.position[0]=300*65536;
        farOrigin.position[1]=5800;
        const auto proxy=gt2view::SceneryRoadCut(t).Cut(farOrigin,remote,0);
        Require(proxy.chunks==std::vector<uint16_t>{0} && std::abs(area(proxy.vertices)-500)<.001,
            "distant terrain with its own texture must not cover the road");
        farOrigin.position[1]=65536;
        Require(gt2view::SceneryRoadCut(t).Cut(farOrigin,remote,0).chunks.empty(),"retain independent overhead geometry");
        m.polygons[0].clut=0;
        for(size_t i=0;i<4;++i){auto v=road.vertices[i];v.z=32;road.vertices.push_back(v);}p.vertex={4,5,6,7};road.polygons.push_back(p);for(auto& cell:t.chunks[0].surfaceGrid.cells)cell={1,0};
        const auto bridge=gt2view::SceneryRoadCut(t).Cut(inst,m,0);
        Require(bridge.chunks.empty() && std::abs(area(bridge.vertices)-900)<.001,"bridge is retained when its own contact deck is closer than the lower road");
        Require(!gt2view::CoursePolygonMesh(t.chunks[0],road.polygons[0],true).contactFan,"flat road retains six vertices");
        road.vertices[2].z=64;
        Require(gt2view::CoursePolygonMesh(t.chunks[0],road.polygons[0],true).indices.size()==12,"non-planar road follows four contact planes");
        Require(gt2view::CoursePolygonMesh(t.chunks[0],road.polygons[0],false).indices.size()==6,"walls retain original geometry");
    }
    CockpitFitChecks(Require);
    CockpitCameraChecks(Require);
    BackdropOrderChecks(Require);
    {
        std::vector<uint8_t> mask(32*64);
        for(size_t y=5;y<15;++y)for(size_t x=4;x<14;++x)mask[y*32+x]=1;
        Require(WindowTintCores(mask,32,32).largest==64,"a continuous tinted pane has a measurable connected core");
        std::fill(mask.begin(),mask.end(),uint8_t(0));
        for(size_t y=3;y<60;y+=6)for(size_t a=0;a<3;++a)for(size_t x=2;x<5;++x)mask[(y+a)*32+x]=1;
        const auto fringe=WindowTintCores(mask,32,32);
        Require(fringe.total>1 && fringe.largest==1,"disconnected texture fringes cannot accumulate into a false window");
    }
    CockpitBodyChecks(Require);
    CockpitWindowChecks(Require);
    {
        gt2::Track t; t.chunks.resize(1); t.uvTable.resize(1);
        auto& uv=t.uvTable[0].nearSet;
        uv.u={0,31,31,0}; uv.v={0,0,31,31}; uv.tpage=256;
        auto& shape=t.chunks[0].road;
        shape.vertices={{0,0,0},{64,0,0},{64,64,0},{0,64,0},{0,-64,0},{64,-64,0}};
        gt2::TrackPolygon a; a.primCode=0x2c; a.vertex={0,1,2,3}; shape.polygons.push_back(a);
        std::vector<uint16_t> words(1024*512,0x1234); words[5]=0; words[1024+5]=0;
        Require(gt2view::CourseTextureSeams(t,words)[0][0].v==uv.v,"free texture silhouettes remain transparent");
        gt2::TrackPolygon b; b.primCode=0x28; b.vertex={1,0,4,5}; shape.polygons.push_back(b);
        const auto fixed=gt2view::CourseTextureSeams(t,words);
        Require(fixed[0][0].v==std::array<uint8_t,4>{2,2,31,31},"shared solid surface trims two-row transparent fringe");
        Require(fixed[0][0].u==uv.u,"seam correction preserves the other texture axis");
        words[10*1024+10]=0;
        Require(gt2view::CourseTextureSeams(t,words)[0][0].v==uv.v,"interior transparency prevents seam cropping");
        words[10*1024+10]=0x1234; shape.polygons[0].primCode|=2;
        Require(gt2view::CourseTextureSeams(t,words)[0][0].v==uv.v,"translucent materials are never cropped");
    }

    gt2::CarModel car;
    car.lods.resize(1);
    car.lods[0].scale = 17;
    car.shadow.scale = 16;
    car.shadow.vertices = {{{-4096,-8192}}, {{4096,-8192}}, {{0,8192}}};
    gt2::CarShadowPolygon p;
    p.vertex = {0,1,2,0}; p.fullyShaded = true;
    car.shadow.polygons.push_back(p);
    auto mesh = gt2::BuildCarShadowMesh(car, 0.04f);
    Require(mesh.size() == 3 && mesh[0].pos[0] == -1 && mesh[0].pos[2] == -2 &&
        mesh[1].pos[0] == 1 && mesh[2].pos[2] == 2, "shadow uses its own scale, not the body scale");
    car.lods[0].scale = 18;
    Require(gt2::BuildCarShadowMesh(car, 0.04f)[0].pos[0] == -1, "body LOD changes cannot resize shadow");
    car.shadow.scale = 17;
    Require(gt2::BuildCarShadowMesh(car, 0.04f)[0].pos[0] == -2, "shadow exponent is applied");
    gt2::CarModel lights;
    lights.lods.resize(1);
    lights.lods[0].scale = 28; // 2^(28 - 16) / 4096 = 1 metre per unit
    lights.lods[0].vertices = {{0,0,0,0}, {1,0,0,0}, {0,1,0,0}, {2,0,0,0}, {3,0,0,0}, {2,1,0,0}};
    gt2::CarPolygon housing, lamp;
    housing.primCode = lamp.primCode = 0x20;
    housing.vertex = {0,1,2,0};
    lamp.vertex = {3,4,5,0};
    lights.lods[0].polygons = {housing, lamp};
    gt2::CarMeshOptions plain;
    plain.wheels = false;
    gt2::CarMeshOptions reversed = plain;
    reversed.reverseDrawOrder = true;
    Require(gt2::BuildCarMesh(lights, plain)[0].pos[0] == 0 && gt2::BuildCarMesh(lights, reversed)[0].pos[0] == 2,
        "reverse draw order puts the later lamp face under its earlier housing");
    {
        gt2::CarModel lens;
        lens.lods.resize(1);
        lens.lods[0].scale = 18; // 1/1024 metre per unit
        lens.lods[0].vertices = {{0,0,2080,0}, {1024,0,2080,0}, {1024,1024,2080,0}, {0,1024,2080,0},
                                 {0,0,2048,0}, {1024,0,2048,0}, {1024,1024,2048,0}, {0,1024,2048,0},
                                 {0,0,1024,0}, {1024,0,1024,0}, {1024,1024,1024,0}, {0,1024,1024,0}};
        gt2::CarPolygon panel, lensFace, decal;
        panel.primCode = lensFace.primCode = decal.primCode = 0x2d; // textured quad with raw texels
        panel.vertex = {0,1,2,3};
        lensFace.vertex = {4,5,6,7}; lensFace.palette = 14;
        decal.vertex = {8,9,10,11}; decal.palette = 13;
        lens.lods[0].polygons = {panel, lensFace, decal};
        const auto lensMesh = gt2::BuildCarMesh(lens, plain);
        bool lifted = true, otherKept = true;
        for (size_t i = 6; i < 12; i++) lifted = lifted && std::abs(lensMesh[i].pos[2] - (2080.f/1024.f + .001f)) < 1e-5f;
        for (size_t i = 12; i < 18; i++) otherKept = otherKept && lensMesh[i].pos[2] == 1;
        Require(lifted && otherKept,
            "a raw-texture lamp lens is lifted clear of the body panel in front of it, without moving other texels");
        for (size_t i = 0; i < 4; ++i) lens.lods[0].vertices[i].z = 0;
        const auto exposed = gt2::BuildCarMesh(lens, plain);
        for (size_t i = 6; i < 12; ++i)
            Require(exposed[i].pos[2] == 2, "an exposed lamp must keep its original position");
    }
    {
        gt2::CarModel panel;
        panel.lods.resize(1);
        panel.lods[0].scale = 28; // 1 metre per unit
        panel.lods[0].vertices = {{0,0,0,0}, {1,0,0,0}, {1,1,0,0}, {0,1,0,0}};
        gt2::CarPolygon front, back;
        front.primCode = back.primCode = 0x2d;
        front.vertex = {0,1,2,3};
        back.vertex = {0,3,2,1};
        panel.lods[0].polygons = {front, back};
        const auto twin = gt2::BuildCarMesh(panel, plain);
        bool allCulled = twin.size() == 12;
        for (const auto& v : twin) allCulled = allCulled && v.cullBack;
        Require(allCulled, "the two sides of a zero-thickness panel are culled per side");
        panel.lods[0].polygons = {front}; // no twin: the console still culls the face from behind (NCLIP)
        bool loneCulled = true;
        for (const auto& v : gt2::BuildCarMesh(panel, plain)) loneCulled = loneCulled && v.cullBack;
        Require(loneCulled, "a lone body face is front-face culled like the console's NCLIP");
        panel.lods[0].polygons = {front, front}; // two layers on one side, not a two-sided panel
        bool anyCulled = false;
        for (const auto& v : gt2::BuildCarMesh(panel, plain)) anyCulled = anyCulled || v.cullBack;
        Require(!anyCulled, "coincident faces with the same winding keep both layers");
        front.primCode = back.primCode = 0x20;
        front.vertex = {1,2,3,0};
        back.vertex = {3,2,1,0};
        panel.lods[0].polygons = {front, back};
        const auto triangles = gt2::BuildCarMesh(panel, plain);
        bool trianglesCulled = triangles.size() == 6;
        for (const auto& v : triangles) trianglesCulled = trianglesCulled && v.cullBack;
        Require(trianglesCulled, "padded triangle keys identify opposite panel faces");
    }
    {
        gt2::CarModel overlay;
        overlay.lods.resize(1);
        overlay.lods[0].scale = 28; // 1 metre per unit
        overlay.lods[0].vertices = {{0,0,0,0}, {1,0,0,0}, {1,1,0,0}, {0,1,0,0}};
        gt2::CarPolygon panel, decal;
        panel.primCode = decal.primCode = 0x2d;
        panel.vertex = decal.vertex = {0,1,2,3};
        panel.renderOrder = 17; // the Espace F1 door panel
        decal.renderOrder = 10; // its lower rocker decal, coplanar with the door
        overlay.lods[0].polygons = {panel, decal};
        const auto overlayMesh = gt2::BuildCarMesh(overlay, plain);
        Require(overlayMesh[0].nearTier == gt2::CarNearTier(17) && overlayMesh[6].nearTier == gt2::CarNearTier(10) &&
                gt2::CarNearTier(10) > gt2::CarNearTier(17),
            "a coplanar decal keeps its nearer authored ordering-table bucket above its panel");
    }
    {
        gt2::CarModel livery;
        livery.lods.resize(1);
        livery.lods[0].vertices = {{-2,0,0,0}, {-1,0,0,0}, {-1,1,0,0}, {-2,1,0,0},
                                   {2,0,0,0}, {1,0,0,0}, {1,1,0,0}, {2,1,0,0}};
        gt2::CarPolygon left, right, other;
        left.primCode = right.primCode = other.primCode = 0x2d;
        left.palette = right.palette = 13;
        other.palette = 2;
        left.vertex = {0,1,2,3};
        right.vertex = {7,6,5,4}; // mirrored corner order
        other.vertex = {4,5,6,7};
        left.u = {10,30,50,70}; left.v = {20,40,60,80};
        right.u = {1,3,5,7}; right.v = {2,4,6,8};
        other.u = {9,9,9,9}; other.v = {9,9,9,9};
        livery.lods[0].polygons = {left, right, other};
        gt2::MirrorUnusedWinfieldLivery(livery);
        const auto& mirrored = livery.lods[0].polygons[1];
        const auto& untouched = livery.lods[0].polygons[2];
        Require(mirrored.u == std::array<uint8_t,4>{70,50,30,10} && mirrored.v == std::array<uint8_t,4>{80,60,40,20},
            "the unused Winfield livery mirrors the complete left-side decal onto the right");
        Require(untouched.u[0] == 9 && untouched.v[0] == 9, "the livery mirror leaves other palettes alone");
    }
    {
        gt2::CarModel covered;
        covered.lods.resize(1);
        covered.lods[0].scale = 17; // 2/4096 metre per unit
        covered.lods[0].bbox = {-10, -10, -10, 0, 10, 1010, 10, 0};
        covered.lods[0].vertices = {{0,0,0,0}, {2048,0,0,0}, {2048,2048,0,0}, {0,2048,0,0},
                                    {512,512,-16,0}, {1536,512,-16,0}, {1536,1536,-16,0}, {512,1536,-16,0}};
        gt2::CarPolygon panel, decal;
        panel.primCode = decal.primCode = 0x2d;
        panel.vertex = {0,1,2,3};
        decal.vertex = {4,5,6,7};
        panel.u = {0,8,8,0}; panel.v = {0,0,8,8};
        decal.u = {16,24,24,16}; decal.v = {16,16,24,24};
        panel.renderOrder = 16;
        decal.renderOrder = 2;
        covered.lods[0].polygons = {panel, decal};
        // The decal is 7.8 mm inside the panel: the depth buffer would hide all of it.
        const auto outsets = gt2::CarDecalOutsets(covered.lods[0]);
        bool panelZero = true, decalLifted = true;
        for (const auto& corner : outsets[0]) panelZero = panelZero && corner[0] == 0 && corner[2] == 0;
        for (const auto& corner : outsets[1]) decalLifted = decalLifted && corner[2] > 0.008f && corner[2] < 0.010f;
        Require(outsets.size() == 2 && panelZero && decalLifted,
            "a covered livery decal is lifted just clear of the panel it lies on");
        gt2::CarMeshOptions options;
        options.wheels = false;
        options.polygonOffsets = &outsets;
        const auto coveredMesh = gt2::BuildCarMesh(covered, options);
        Require(coveredMesh.size() == 12 && coveredMesh[0].pos[2] == 0 && coveredMesh[6].pos[2] < 0 && coveredMesh[6].decalNear && !coveredMesh[0].decalNear,
            "covered livery requests depth priority without moving its source surface");
        auto coplanar = covered.lods[0];
        for (auto& vertex : coplanar.vertices) vertex.z = 0;
        coplanar.polygons[0].renderOrder = coplanar.polygons[1].renderOrder = 16;
        std::swap(coplanar.polygons[0],coplanar.polygons[1]);
        const auto ordered = gt2::CarDecalOutsets(coplanar);
        Require(ordered[0][0][2] > 0 && ordered[1][0] == std::array<float,3>{},
            "the earlier coplanar decal retains file-order depth priority without moving geometry");
        covered.lods[0].polygons[1].renderOrder = 20; // authored farther: meant to stay behind
        const auto behind = gt2::CarDecalOutsets(covered.lods[0]);
        bool behindZero = true;
        for (const auto& corner : behind[1]) behindZero = behindZero && corner[0] == 0 && corner[1] == 0 && corner[2] == 0;
        Require(behindZero, "a layer authored behind its panel is not lifted over it");
        covered.lods[0].polygons[1] = decal;
        covered.lods[0].polygons[1].vertex = {0,1,6,7};
        covered.lods[0].polygons[0].palette = 9;
        const auto joined = gt2::CarDecalOutsets(covered.lods[0]);
        options.polygonOffsets = &joined;
        const auto joinedMesh = gt2::BuildCarMesh(covered,options);
        options.polygonOffsets = nullptr;
        const auto sourceMesh = gt2::BuildCarMesh(covered,options);
        for (size_t i=0;i<joinedMesh.size();++i)
            for(size_t axis=0;axis<3;++axis)
                Require(joinedMesh[i].pos[axis] == sourceMesh[i].pos[axis],
                    "decal depth priority preserves every shared body vertex");

        covered.lods[0].vertices = {{-2000,1000,-2000,0},{2000,1000,-2000,0},
            {2000,1000,2000,0},{-2000,1000,2000,0},
            {-100,900,0,0},{100,900,0,0},{100,1100,0,0},{-100,1100,0,0}};
        covered.lods[0].polygons[1] = decal;
        const auto crossing = gt2::CarDecalOutsets(covered.lods[0]);
        for (const auto& corner : crossing[1])
            Require(corner == std::array<float,3>{}, "a nearby glass plane does not lift a perpendicular body face");
    }
    // 30-degree bank; a shadow stored 0.4 m below the body must land 4 cm
    // above the ground, independent of the suspension's body-space height.
    float ground[16] = {0.8660254f,0.5f,0,0, -0.5f,0.8660254f,0,0, 0,0,1,0, 10,20,30,1};
    gt2::GroundShadowMatrix(ground,-0.4f);
    Require(std::abs((ground[13]-0.4f*ground[5])- (20+0.04f*0.8660254f))<1e-5f &&
        std::abs((ground[12]-0.4f*ground[4])-9.98f)<1e-5f, "shadow follows banked ground instead of body height");
    gt2::Track track;
    track.sceneryModels.resize(1);
    track.sceneryLods = {{{150u * 65536u, 0}}};
    auto& model = track.sceneryModels[0];
    model.scaleExponent = 25;
    model.polygons.resize(1);
    model.boundsMin = {-80,-10,-80}; model.boundsMax = {7456,108,2680};
    gt2::TrackSceneryInstance instance;
    instance.scale = {4096,4096,4096};
    for (bool maxDetail : {false,true}) {
        Require(gt2view::SceneryEntry(track,instance,0,UINT32_MAX,1e9,-1,maxDetail)==0,
            "full distance reveals large scenery outside original masks and LOD cutoff");
        Require(gt2view::SceneryEntry(track,instance,0,UINT32_MAX,10000,250,maxDetail)==0,
            "extended radius includes large scenery outside original masks");
    }
    Require(gt2view::SceneryEntry(track,instance,0,0,0,0,false)==-1,
        "original distance retains authored masks");
    model.boundsMax = {80,108,80};
    Require(gt2view::SceneryEntry(track,instance,0,UINT32_MAX,1e9,-1,false)==0,
        "full distance reveals small scenery outside original masks");
    // Full-course detail must respect the authored empty near representation.
    track.sceneryModels.resize(2);
    track.sceneryModels[0].polygons.clear();
    track.sceneryModels[1].polygons.resize(1);
    track.sceneryLods[0]={{50u*65536u,0},{300u*65536u,1}};
    Require(gt2view::SceneryEntry(track,instance,0,UINT32_MAX,1e9,-1,false)==0,
        "full detailed course never resurrects a distant-only copy past an empty near LOD");
    Require(gt2view::SceneryEntry(track,instance,0,UINT32_MAX,100,500,false)==1,
        "partial course retains its distant fallback representation");
    Require(gt2view::SceneryEntry(track,instance,1,0,0,0,false)==0,
        "original drawing still respects the empty near LOD");

    Require(gt2view::SceneryEntry(track,instance,1,0,0,-1,true)==0,
        "maximum detail preserves the empty near LOD of distant-only scenery");
    Require(gt2view::SceneryEntry(track,instance,1,100u*65536u,10000,-1,true)==0,
        "full course keeps distant proxies hidden even with maximum detail");
    Require(gt2view::SceneryEntry(track,instance,1,100u*65536u,10000,500,true)==1,
        "maximum detail still draws distant-only scenery at its authored far distance");

    {
        gt2::Track road;
        road.chunks.resize(1);
        auto& chunk=road.chunks.front();
        chunk.road.vertices={{0,0,0},{640,0,0},{640,0,640},{0,0,640},{1280,0,0},{1280,0,640}};
        gt2::TrackPolygon tile;
        tile.primCode=0x2c;
        tile.vertex={0,1,2,3};
        chunk.road.polygons.push_back(tile);
        tile.vertex={1,4,5,2};
        chunk.road.polygons.push_back(tile);
        chunk.surfaceGrid.cells[0]={0,1};
        gt2::TrackUvSet atlas;
        atlas.u={0,31,31,0};
        atlas.v={0,0,31,31};
        std::vector<std::vector<gt2::TrackUvSet>> uv{{atlas,atlas}};
        Require(gt2view::AlignAsphalt(road,uv)==1 && uv[0][1].u[0]==31 && uv[0][1].u[3]==31 &&
                uv[0][1].v==atlas.v,"shared asphalt edge samples match");
        uv[0][1]=atlas;
        std::swap(uv[0][1].u,uv[0][1].v);
        Require(gt2view::AlignAsphalt(road,uv)==1 && uv[0][1].u[0]==31 && uv[0][1].u[3]==31 &&
                uv[0][1].v==atlas.v,"rotated square asphalt tiles share both edge endpoints");
        Require(gt2view::AlignAsphalt(road,uv)==0,"aligned asphalt is stable");
        uv[0][1]=atlas;
        uv[0][1].clut=1;
        Require(gt2view::AlignAsphalt(road,uv)==0,"unrelated palettes stay separate");
        uv[0][1]=atlas;
        chunk.surfaceGrid.cells[0]={0};
        Require(gt2view::AlignAsphalt(road,uv)==0,"road decals keep authored mapping");
    }
    gt2::Track surface;
    surface.chunks.resize(1);
    surface.chunks[0].road.vertices={{0,0,0},{640,0,0},{0,640,0}};
    gt2::TrackPolygon face;face.primCode=0x20;face.vertex={0,1,2,0};
    surface.chunks[0].road.polygons.push_back(face);
    gt2::TrackSceneryModel patch;
    patch.scaleExponent=22;
    patch.vertices={{64,0,-64},{320,0,-64},{64,0,-320}};
    gt2::TrackSceneryPolygon coarse;coarse.primCode=0x20;coarse.vertex={0,1,2,0};coarse.sortFarthest=true;
    patch.polygons.push_back(coarse);
    gt2::TrackSceneryInstance placement;placement.scale={4096,4096,4096};
    const gt2view::SceneryDetailIndex detail(surface);
    auto match=detail.Match(placement,patch);
    Require(match[0]==std::vector<uint16_t>{0},"coarse corners inside a subdivided surface identify its detailed replacement");
    Require(gt2view::DetailedReplacementVisible(match[0],{true}),"detailed surface replaces duplicate coarse surface");
    Require(!gt2view::DetailedReplacementVisible(match[0],{false}),"missing detailed surface keeps coarse fallback");
    placement.position[1]=65536;
    Require(detail.Match(placement,patch)[0].empty(),"independent geometry above the road is retained");
    placement.position[1]=1024;
    Require(!detail.Match(placement,patch)[0].empty(),"format quantisation does not break surface matching");

    placement.position={};
    auto banked=patch;
    banked.vertices={{64,0,-64},{256,0,-64},{256,64,-256},{64,64,-256}};
    banked.polygons[0].primCode=0x28;banked.polygons[0].vertex={0,1,2,3};
    Require(detail.Match(placement,banked)[0]==std::vector<uint16_t>{0},
        "two real anchors plus an in-road footprint identify a lifted coarse bank");
    banked.vertices[2].x=1024;
    Require(detail.Match(placement,banked)[0].empty(),
        "a two-anchor structure extending outside the road remains visible");
    banked.vertices[2].x=256;placement.position[1]=65536;
    Require(detail.Match(placement,banked)[0].empty(),
        "an elevated independent structure has no real anchors and is retained");

    gt2::Track rounded;
    rounded.chunks.resize(1);
    rounded.chunks[0].road.vertices={{0,0,0},{640,0,0},{640,640,0},{0,640,0},
                                   {0,0,320},{640,0,320},{640,640,320},{0,640,320}};
    rounded.sceneryModels.resize(2);
    auto& copy=rounded.sceneryModels[1];copy.scaleExponent=22;
    for(const auto& v:rounded.chunks[0].road.vertices) copy.vertices.push_back({v.x,v.z,int16_t(-v.y)});
    for(const std::array<uint16_t,4> corners : {std::array<uint16_t,4>{0,1,2,3},{4,5,6,7},{0,4,5,1},{3,2,6,7}}) {
        gt2::TrackPolygon detailed;detailed.primCode=0x28;detailed.vertex=corners;
        rounded.chunks[0].road.polygons.push_back(detailed);
        gt2::TrackSceneryPolygon reduced;reduced.primCode=0x28;reduced.vertex=corners;reduced.sortFarthest=true;
        copy.polygons.push_back(reduced);
    }
    rounded.sceneryLods={{{80u*65536u,0},{500u*65536u,1}}};
    placement.position={12288,33792,22528};
    const gt2view::SceneryDetailIndex roundedIndex(rounded);
    std::vector<std::array<float,3>> joined;
    const auto registered=roundedIndex.Match(placement,copy,&joined);
    for(const auto& polygon:registered) Require(polygon==std::vector<uint16_t>{0},"rounded distant origin matches the same detailed structure");
    const auto joinedMatrix=gt2::SceneryInstanceMatrix(placement,copy);
    for(size_t vi=0;vi<joined.size();++vi) {
        const auto expected=gt2::TrackVertexToWorld(rounded.chunks[0],rounded.chunks[0].road.vertices[vi]);
        for(size_t axis=0;axis<3;++axis) {
            const float actual=joinedMatrix[axis]*joined[vi][0]+joinedMatrix[4+axis]*joined[vi][1]+joinedMatrix[8+axis]*joined[vi][2]+joinedMatrix[12+axis];
            Require(std::abs(actual-expected[axis])<1e-5f,"surviving coarse neighbours share exact detailed boundary positions");
        }
    }
    rounded.sceneryLods[0].erase(rounded.sceneryLods[0].begin());
    for(const auto& polygon:roundedIndex.Match(placement,copy))
        Require(polygon.empty(),"independent near-visible structure is not registered away");

    gt2::Track visibility;visibility.chunks.resize(3);
    visibility.chunks[1].centre[0]=501*65536;visibility.chunks[2].centre[0]=100*65536;
    const std::vector<uint16_t> retailEntries={0xc000,0xc001};
    auto extended=retailEntries;
    gt2view::ExtendTrackEntries(extended,visibility,{0,0,0},500);
    Require(extended==std::vector<uint16_t>({0,0xc001,2}),"radius promotes existing glow-only entries and adds missing geometry");
    extended=retailEntries;gt2view::ExtendTrackEntries(extended,visibility,{0,0,0},0);
    Require(extended==retailEntries,"original range preserves original entry flags");
    gt2view::ExtendTrackEntries(extended,visibility,{0,0,0},-1);
    Require(extended==std::vector<uint16_t>({0,1,2}),"entire course promotes all geometry without duplicates");
    gt2::Track bounded;bounded.chunks.resize(2);
    for(size_t i=0;i<2;++i) {
        bounded.chunks[i].centre[0]=int32_t(i?600:100)*65536;
        auto& box=bounded.chunks[i].bounds[0];const int32_t left=int32_t(i?400:600)*65536;
        box.x={left,left+50*65536,left+50*65536,left};box.z={0,0,65536,65536};box.yHigh=65536;
    }
    std::vector<uint16_t> boundedEntries={0xc000};
    gt2view::ExtendTrackEntries(boundedEntries,bounded,{0,0,0},500);
    Require(boundedEntries==std::vector<uint16_t>({0xc000,1}),
        "draw radius follows geometry bounds even when sorting centres lie outside them");
    Require(!gt2view::BeyondDrawDistance(400.0*400,500) && gt2view::BeyondDrawDistance(600.0*600,500),
        "a positive draw distance caps chunks and scenery beyond it");
    Require(!gt2view::BeyondDrawDistance(1e10,0) && !gt2view::BeyondDrawDistance(1e10,-1),
        "original and entire-course distances are not capped");

    // A numeric Draw Distance keeps a chunk whose box reaches into the radius; the far clip cuts the rest.
    gt2::TrackChunk box;
    box.bounds[0].x={-65536,65536,65536,-65536};box.bounds[0].z={-65536,-65536,65536,65536};
    box.bounds[0].yLow=-65536;box.bounds[0].yHigh=65536;
    Require(gt2view::ChunkNearestDistance(box,{0,0,0},0)==0,"a chunk under the eye is at zero distance");
    Require(std::abs(gt2view::ChunkNearestDistance(box,{10,0,0},0)-9)<1e-4,"the chunk distance is measured to its nearest point");
    Require(std::abs(gt2view::ChunkNearestDistance(box,{0,10,0},0)-9)<1e-4,"the chunk distance includes height");
    Require(gt2view::ChunkNearestDistance(box,{100,0,0},1)>90,"an unauthored box falls back to the chunk centre");

    // 0x80020FD8: max + mid / 2 + min / 4 of the centre components, the original's chunk distance key.
    gt2::TrackChunk keyed;
    Require(gt2view::ChunkDistanceKey(keyed,{0,0,0})==0,"a chunk under the eye has key zero");
    Require(std::abs(gt2view::ChunkDistanceKey(keyed,{10,0,0})-10)<1e-4,"the key grows with the largest axis");
    Require(std::abs(gt2view::ChunkDistanceKey(keyed,{10,10,0})-15)<1e-4,"the key uses max + mid / 2");
    Require(std::abs(gt2view::ChunkDistanceKey(keyed,{10,10,10})-17.5)<1e-4,"the key uses max + mid / 2 + min / 4");

}

// Read the independent shadow header by walking the packed body sections, then
// compare every emitted corner to its raw coordinate and the shadow exponent.
void CheckCar(const std::vector<uint8_t>& bytes, const std::string& path, size_t& affected) {
    auto u16 = [&](size_t p) { return uint16_t(bytes.at(p) | unsigned(bytes.at(p+1)) << 8); };
    auto u32 = [&](size_t p) { return uint32_t(u16(p)) | uint32_t(u16(p+2)) << 16; };
    const auto car = gt2::ParseCarModel(bytes);
    gt2::CarMeshOptions bodyOptions;bodyOptions.wheels=false;
    const auto body=gt2::BuildCarMesh(car,bodyOptions);
    const auto& bodyLod=car.lods.at(0);
    const double bodyScale=gt2::CarBodyMetresPerUnit(bodyLod);
    size_t emitted=0,liftedLamps=0;
    for(const auto& face:bodyLod.polygons) {
        const size_t tri[]{0,1,2},quad[]{0,1,3,1,2,3};
        const auto* indices=face.IsQuad()?quad:tri;
        bool moved=false;
        for(size_t k=0;k<(face.IsQuad()?6u:3u);++k) {
            const auto& source=bodyLod.vertices[face.vertex[indices[k]]];
            const auto& actual=body.at(emitted++);
            const double dx=actual.pos[0]-source.x*bodyScale,dy=actual.pos[1]-source.y*bodyScale,dz=actual.pos[2]-source.z*bodyScale;
            const double distance=std::sqrt(dx*dx+dy*dy+dz*dz);
            Require(distance<=.05101,path+": body displacement is bounded");moved|=distance>1e-5;
        }
        if(moved){Require(face.IsTextured() && (face.primCode & gt2::CarPolygon::kCodeRawTexture) && face.palette==14,path+": only lamp lenses move");++liftedLamps;}
    }
    if(path.find("uss1n.cdo")!=std::string::npos) {
        Require(liftedLamps>0,"Shelby Series 1 covered lenses are corrected");
        std::cout<<"SHELBY_LAMPS "<<liftedLamps<<'\n';
    }

    if (car.shadow.polygons.empty()) return;
    size_t header = 0x884;
    for (uint32_t lod = 0; lod < u32(0x868); ++lod) {
        size_t length = 0x50;
        const size_t stride[] = {8,4,16,16,0,0,28,28,0,0};
        for (size_t i=0; i<10; ++i) length += u16(header+i*2) * stride[i];
        header += length;
    }
    const int exponent = int16_t(u16(header+24));
    Require(car.shadow.scale == exponent, path + ": shadow header scale");
    auto mesh = gt2::BuildCarShadowMesh(car, gt2::CarShadowHeight(car));
    size_t corner = 0;
    const size_t order[] = {0,1,2,0,2,3};
    for (const auto& polygon : car.shadow.polygons) {
        for (size_t k=0; k<(polygon.quad ? 6u : 3u); ++k) {
            const size_t offset = header+28+size_t(polygon.vertex[order[k]])*4;
            const float x = float(int16_t(u16(offset))) * float(std::pow(2.0, exponent-16)) / 4096;
            const float z = float(int16_t(u16(offset+2))) * float(std::pow(2.0, exponent-16)) / 4096;
            const auto& v = mesh.at(corner++);
            Require(std::abs(v.pos[0]-x)<1e-6f && std::abs(v.pos[2]-z)<1e-6f && std::isfinite(v.pos[1]), path+": emitted shadow coordinate");
        }
    }
    Require(corner == mesh.size(), path+": complete shadow topology");
    if (exponent != car.lods[0].scale) {
        ++affected;
        std::cout << "SHADOW_SCALE " << path << " body=" << car.lods[0].scale << " shadow=" << exponent
            << " old_linear_error=" << std::pow(2.0, car.lods[0].scale-exponent) << '\n';
    }
}

void Scan(const char* path, bool carsOnly=false) {
    gt2::DiscImage disc(path);
    std::vector<uint8_t> block(32*gt2::DiscImage::kRawSectorSize), single(gt2::DiscImage::kRawSectorSize);
    disc.ReadRawSectors(0,32,block.data());
    for(uint32_t sector=0;sector<32;++sector) {
        disc.ReadRawSector(sector,single.data());
        Require(std::equal(single.begin(),single.end(),block.begin()+sector*single.size()), "bulk disc reads preserve sector boundaries");
    }
    disc.ReadRawSectors(disc.SectorCount(),0,nullptr);
    bool rejected=false;
    try { disc.ReadRawSectors(disc.SectorCount()-1,2,block.data()); }
    catch(const std::runtime_error&) { rejected=true; }
    Require(rejected,"bulk read cannot cross image end");
    gt2::GtfsVolume vol(disc);
    size_t cars=0, affected=0, tracks=0, fullRangeInstances=0, cameraSamples=0, replacements=0;
    for (const auto& file : vol.Files()) {
        const std::string& p = file.path;
        if (p.ends_with(".cdo.gz") || p.ends_with(".cno.gz") || p.ends_with(".cdo") || p.ends_with(".cno")) {
            CheckCar(vol.Read(file), p, affected); ++cars;
        }
        if (carsOnly || (!p.ends_with(".tro.gz") && !p.ends_with(".tro"))) continue;
        const auto track = gt2::ParseTrack(vol.Read(file));
        ++tracks;
        gt2::PsxVram texture;
        const auto suffix=p.find(".tro");
        texture.LoadTimPack(vol.Read(p.substr(0,suffix)+".trp"));
        const auto seamUvs=gt2view::CourseTextureSeams(track,texture.Words());
        size_t seamCount=0;
        for(size_t ci=0;ci<track.chunks.size();++ci) for(size_t pi=0;pi<track.chunks[ci].road.polygons.size();++pi) {
            const auto& poly=track.chunks[ci].road.polygons[pi];
            if(!poly.IsTextured()) continue;
            const auto& original=track.uvTable[poly.uvIndex].nearSet;
            const auto& fixed=seamUvs[ci][pi];
            if(fixed.u==original.u && fixed.v==original.v) continue;
            ++seamCount;
            Require(!(poly.primCode&2),p+": seam cropping excludes translucent polygons");
            for(size_t k=0;k<(poly.IsQuad()?4u:3u);++k)
                Require(std::abs(int(fixed.u[k])-int(original.u[k]))<=2 && std::abs(int(fixed.v[k])-int(original.v[k]))<=2,
                    p+": seam correction is at most two source texels");
        }
        if(p=="crsobj/parma.tro.gz" || p=="crsobj/parma.tro") Require(seamCount>0,"Midfield real cliff cutout seam is detected");
        std::cout<<"SEAMS "<<p<<" joined_polygons="<<seamCount<<'\n';
        const gt2view::SceneryDetailIndex detailIndex(track);
        for(const auto& cameraChunk:track.chunks) {
            const std::array<float,3> eye={cameraChunk.centre[0]/65536.0f,cameraChunk.centre[1]/65536.0f,cameraChunk.centre[2]/65536.0f};
            auto entries=cameraChunk.renderList;
            gt2view::ExtendTrackEntries(entries,track,eye,500);
            std::vector<bool> drawn(track.chunks.size(),false);
            for(auto entry:entries) if((entry&0x3fff)<drawn.size() && (entry>>14)<=2) drawn[entry&0x3fff]=true;
            for(size_t ci=0;ci<track.chunks.size();++ci) {
                if(drawn[ci]) continue;
                // A chunk centre is a sorting anchor, not necessarily inside its
                // geometry. Check actual road vertices against the draw radius.
                for(const auto& vertex:track.chunks[ci].road.vertices) {
                    const auto world=gt2::TrackVertexToWorld(track.chunks[ci],vertex);double squared=0;
                    for(size_t axis=0;axis<3;++axis){const double d=world[axis]-eye[axis];squared+=d*d;}
                    Require(squared>500*500,p+": in-range road geometry omitted in chunk "+std::to_string(ci));
                }
            }
        }
        size_t replacedHere=0;
        for (const auto& instance : track.sceneryInstances) {
            const auto& lods=track.sceneryLods.at(instance.lodList);
            const int highest=gt2view::HighestSceneryLod(track,lods);
            if (highest<0) continue;
            ++fullRangeInstances;
            const auto matched=detailIndex.Match(instance,track.sceneryModels[lods[highest].model]);
            std::vector<bool> allDrawn(track.chunks.size(),true),noneDrawn(track.chunks.size(),false);
            for(const auto& patch:matched) if(!patch.empty()) {
                ++replacedHere;
                Require(gt2view::DetailedReplacementVisible(patch,allDrawn),p+": full course supplies the replacement patch");
                Require(!gt2view::DetailedReplacementVisible(patch,noneDrawn),p+": coarse fallback remains without detailed geometry");
                for(auto chunk:patch) Require(chunk<track.chunks.size(),p+": replacement references a real course chunk");
            }
            for (const auto& chunk : track.chunks) {
                ++cameraSamples;
                const std::array<double,3> eye = {chunk.centre[0]/65536.0, chunk.centre[1]/65536.0, chunk.centre[2]/65536.0};
                const std::array<std::array<double,3>,3> axes = {{{1,0,0},{0,-1,0},{0,0,1}}};
                const auto distance=gt2::SceneryLodMeasure(gt2::SceneryCameraSpace(instance, eye, axes), gt2::SceneryLodK(256,instance.lodDivisor));
                Require(gt2view::SceneryEntry(track,instance,0,distance,1e12,-1,false)==0 &&
                        gt2view::SceneryEntry(track,instance,0,distance,1e12,-1,true)==0,
                    p+": full course selects authored near detail, including empty distant-copy sentinels");
            }
        }
        replacements+=replacedHere;
        std::cout << "TRACK " << p << " chunks=" << track.chunks.size() << " full_range_instances=" << track.sceneryInstances.size() << " replacements=" << replacedHere << '\n';
        if (p == "crsobj/parma.tro.gz" || p == "crsobj/parma.tro") {
            Require(track.sceneryInstances.size()>83, "Midfield regression instances exist");
            for(size_t i : {42u,70u,83u}) {
                const auto& instance=track.sceneryInstances[i];
                Require(gt2view::SceneryEntry(track,instance,0,UINT32_MAX,1e12,-1,false)==0,
                    "Midfield mountain, road and tunnel remain drawn at full range");
            }
            gt2view::SceneryDetailIndex detail(track);
            for(size_t i : {127u,128u,134u,135u}) {
                const auto& instance=track.sceneryInstances[i];
                const auto& lods=track.sceneryLods[instance.lodList];
                const int entry=gt2view::SceneryEntry(track,instance,0,UINT32_MAX,1e12,-1,false);
                Require(entry==0 && track.sceneryModels[lods[entry].model].polygons.empty(),
                    "Midfield full course excludes lifted straight and hillside fallback meshes at every distance");
                Require(!track.sceneryModels[lods.back().model].polygons.empty(),
                    "Midfield regression exercises a real distant fallback");
            }
            const auto tunnel=detail.Match(track.sceneryInstances[83],track.sceneryModels[130]);
            const auto road=detail.Match(track.sceneryInstances[70],track.sceneryModels[133]);
            const auto mountain=detail.Match(track.sceneryInstances[42],track.sceneryModels[47]);
            const auto grid=detail.Match(track.sceneryInstances[127],track.sceneryModels[124]);
            Require(!grid[11].empty(),"Midfield shifted start-straight asphalt matches detailed road");
            const auto straight=detail.Match(track.sceneryInstances[128],track.sceneryModels[125]);
            Require(!straight[21].empty(),"Midfield second shifted straight copy cannot cover cars");
            Require(!tunnel.back().empty(),"Midfield tunnel cap matches detailed tunnel boundary vertices");
            Require(std::all_of(road.begin(),road.end(),[](const auto& match){return !match.empty();}),
                "Midfield duplicate road polygons match detailed road boundary vertices");
            Require(std::all_of(mountain.begin(),mountain.end(),[](const auto& match){return match.empty();}),
                "Midfield distant mountain is independent scenery, never a road replacement");
            std::vector<bool> drawn(track.chunks.size(),true);
            Require(gt2view::DetailedReplacementVisible(tunnel.back(),drawn),"detailed tunnel replaces its coarse cap");
            drawn[tunnel.back().front()]=false;
            Require(!gt2view::DetailedReplacementVisible(tunnel.back(),drawn),"coarse polygon remains when its detailed replacement is absent");
            Require(track.sceneryModels.at(130).polygons.back().sortFarthest,
                "Midfield tunnel cap carries the original scenery depth bias");
            for(const auto& polygon : track.sceneryModels.at(133).polygons)
                Require(polygon.sortFarthest,"Midfield distant road carries the original scenery depth bias");
        }
    }
    Require(cars>0 && (carsOnly || tracks>0), "disc scan must visit requested assets");
    std::cout << "CORPUS cars=" << cars << " scale_mismatches=" << affected << " tracks=" << tracks
        << " full_range_instances=" << fullRangeInstances << " replacement_polygons=" << replacements << " camera_samples=" << cameraSamples << '\n';
}
void Music(const char* discPath, const char* outDir) {
    gt2::DiscImage disc(discPath);
    const auto exe=gt2::LoadExeImage(disc);
    std::filesystem::create_directories(outDir);
    for (int id=0; id<21; ++id) {
        gt2::audio::MusicPlayer player;
        player.Open(discPath,exe); player.SetVolume(240); player.Play(id,false);
        std::vector<float> mix(44100*15*2,0);
        for (size_t at=0; at<mix.size()/2; at+=441) player.MixStream(mix.data()+at*2,441);
        double squared=0, peak=0;
        std::vector<int16_t> pcm(mix.size());
        for(size_t i=0;i<mix.size();++i) {
            Require(std::isfinite(mix[i]),"music output finite");
            squared+=double(mix[i])*mix[i]; peak=std::max(peak,double(std::abs(mix[i])));
            pcm[i]=int16_t(std::clamp(mix[i]*32767,-32768.0f,32767.0f));
        }
        std::ofstream file(std::filesystem::path(outDir)/(std::to_string(id)+".wav"),std::ios::binary);
        auto word=[&](uint32_t n,int bytes){ for(int b=0;b<bytes;++b) file.put(char(n>>(b*8))); };
        file.write("RIFF",4); word(36+uint32_t(pcm.size()*2),4); file.write("WAVEfmt ",8);
        word(16,4);word(1,2);word(2,2);word(44100,4);word(176400,4);word(4,2);word(16,2);
        file.write("data",4);word(uint32_t(pcm.size()*2),4);file.write(reinterpret_cast<const char*>(pcm.data()),pcm.size()*2);
        std::cout<<"MUSIC "<<exe.fileName<<" track="<<id<<" rms="<<std::sqrt(squared/mix.size())<<" peak="<<peak<<'\n';
    }
}
}
int main(int argc, char** argv) {
    try {
        Fixtures();
        if (argc==4 && std::string(argv[1])=="--music") Music(argv[2],argv[3]);
        else if (argc==4 && std::string(argv[1])=="--cockpits") CockpitCorpus(argv[2],argv[3],Require);
        else if (argc==3 && std::string(argv[1])=="--cars") Scan(argv[2],true);
        else for (int i=1; i<argc; ++i) Scan(argv[i]);
        std::cout << "PASS " << checks << " checks\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL " << e.what() << '\n'; return 1;
    }
}


