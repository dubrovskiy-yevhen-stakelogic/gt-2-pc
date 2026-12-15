#include "gt4_track_menu.h"
#include "game/shell/gt4_grid.h"
#include "game_window.h"
#include "mods.h"
#include "arcade_race.h"
#include "pc_overlay.h"
#include "game/shell/race_field.h"
#include "panel.h"
#include "race_view.h"
#include "gt2formats/json.h"
#include "gt2formats/car_info.h"
#include "gt2formats/gtmode_tables.h"
#include "gt2formats/png_reader.h"
#include "gt2view/movie_view.h"
#include "platform/os/keys.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <cstring>
#include <stdexcept>

namespace gt2game {
namespace {
struct Variant {std::string id,name;int cars=6;};
struct Group {std::string id;int category=0;std::vector<Variant> variants;};
struct Selection {std::string group="tsukuba";int variant=0;bool time=false;};
Selection remembered;
struct Restore {
 GameWindow& w;bool native;float clear[3];
 explicit Restore(GameWindow& window):w(window),native(w.NativeMenuEnabled()) {std::copy_n(w.Renderer().clearColor,3,clear);w.EnableNativeMenu(false);w.SetDrivingActive(false);w.BlockMenuInputUntilRelease();}
 ~Restore(){w.CancelStereoScene();w.SetDrivingActive(false);w.EnableNativeMenu(native);w.BlockMenuInputUntilRelease();std::copy_n(clear,3,w.Renderer().clearColor);w.ResetPacing();}
};
void UploadPage(gt2view::SceneRenderer& r,const std::filesystem::path& path,const std::filesystem::path& gridPage) {
 const auto image=gt2::ReadPngFile(path.string());
 if(image.width!=1280 || image.height!=720)throw std::runtime_error("GT4 catalog page must be 1280 x 720");
 std::vector<uint32_t> pixels(size_t(image.width)*size_t(image.height));std::memcpy(pixels.data(),image.rgba.data(),image.rgba.size());
 // Older packs baked the original two-car limit into every grid page.
 if(!gridPage.empty()){
  const auto label=gt2::ReadPngFile(gridPage.string());
  if(label.width==image.width && label.height==image.height)
   for(size_t y=530;y<566;++y)std::memcpy(&pixels[y*1280+970],label.rgba.data()+4*(y*1280+970),140*4);
 }
 if(VrMode())std::fill(pixels.begin()+1280*670,pixels.end(),0xff1d1810u); // replace baked PlayStation hints with VR panel below
 r.UploadExternalTexture(gt2view::MovieView::kTexelBase,uint32_t(pixels.size()),pixels.data());
}
std::vector<gt2view::DrawItem> Page(gt2view::SceneRenderer& r,float fade) {
 const float aspect=r.AspectRatio(),kx=std::min(1.f,(16.f/9.f)/aspect),ky=std::min(1.f,aspect/(16.f/9.f));
 const float corners[4][4]={{-kx,-ky,0,0},{kx,-ky,1280,0},{kx,ky,1280,720},{-kx,ky,0,720}};
 std::vector<gt2view::SceneVertex> vertices;
 for(int i:{0,1,2,0,2,3}){gt2view::SceneVertex v{};v.pos[0]=corners[i][0];v.pos[1]=corners[i][1];v.pos[2]=1;v.texel[0]=corners[i][2];v.texel[1]=corners[i][3];v.color[0]=v.color[1]=v.color[2]=fade;v.flags=gt2view::kTextured|gt2view::kExternalTexture;v.page=gt2view::MovieView::kTexelBase;v.clut=1280u|(720u<<16);vertices.push_back(v);}
 r.SetVertices(gt2view::MovieView::kVertexBase,vertices);gt2view::DrawItem item;item.firstVertex=gt2view::MovieView::kVertexBase;item.vertexCount=6;item.mvp[0]=item.mvp[5]=item.mvp[10]=item.mvp[15]=1;return {item};
}
bool Press(GameWindow& w,int key,uint16_t button){return w.Pressed(key)||w.PadPressed(button);}
}
bool HasGt4TrackMenu(const std::string& pack){return !pack.empty() && std::filesystem::is_regular_file(std::filesystem::path(pack)/"menu/catalog.json");}
void RunGt4TrackMenu(GameWindow& window,const gt2::DiscImage& disc,const gt2::GtfsVolume& vol,const ArcadeModeOptions& options,const std::string& car,int paint,int level,char carClass) {
 const std::filesystem::path pack=options.gt4Tracks;const auto catalog=gt2::json::ReadFile((pack/"menu/catalog.json").string());std::vector<Group> groups;
 const auto& entries=catalog.Require("groups");
 for(size_t i=0;i<entries.Size();++i){const auto& e=entries.At(i);Group g;g.id=e.Require("id").AsString();g.category=int(e.IntAt("category"));const auto& variants=e.Require("variants");
  for(size_t j=0;j<variants.Size();++j){const auto& v=variants.At(j);Variant a{v.Require("id").AsString(),v.Require("name").AsString(),int(v.IntAt("cars"))};if(a.id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_")!=std::string::npos || a.cars<1 || a.cars>6)throw std::runtime_error("invalid GT4 catalog entry");if(std::filesystem::is_regular_file(pack/"tracks"/("gt4_"+a.id+".json")))g.variants.push_back(a);}
  if(!g.variants.empty())groups.push_back(std::move(g));}
 if(groups.empty())return;
 std::string gridTemplate;
 for(const auto& group:groups)for(const auto& v:group.variants)
  if(v.cars==6 && gridTemplate.empty())gridTemplate=v.id;
 if(std::getenv("GT2_GT4_MENU_TEST"))if(const char* track=std::getenv("GT2_GT4_MENU_TEST_TRACK"))remembered.group=track;
 size_t selected=0;for(size_t i=0;i<groups.size();++i)if(groups[i].id==remembered.group)selected=i;
 int variant=std::clamp(remembered.variant,0,int(groups[selected].variants.size())-1);bool time=remembered.time;std::string raceError;bool dirty=true;int changedAt=window.Field(),navHold=0,navPrevious=0,lastGrid=-1;Restore restore(window);
 Panels vrHints(window.Renderer(),disc,vol);
 auto& renderer=window.Renderer();renderer.clearColor[0]=renderer.clearColor[1]=renderer.clearColor[2]=0;window.SetTitle("Gran Turismo 4 - Arcade course selection");
 std::printf("GT4 catalog: enter %zu groups, selected car %s paint %d\n",groups.size(),car.c_str(),paint);
 namespace ps=gt2::input::ps1;
 for(;;){
  if(!window.BeginFrame())break;
  if(options.quitAfter>0 && window.Field()>=options.quitAfter)break;
  if((VrMode() && window.PadPressed(ps::kTriangle)) || Press(window,gt2::keys::kEscape,ps::kCircle)||window.Pressed(gt2::keys::kBack)||Press(window,gt2::keys::kDelete,ps::kSquare))break;
  int direction=int(Press(window,gt2::keys::kDown,ps::kDown))-int(Press(window,gt2::keys::kUp,ps::kUp));
  const int held=int(window.Held(gt2::keys::kDown)||(window.Pad().buttons&ps::kDown)!=0)-int(window.Held(gt2::keys::kUp)||(window.Pad().buttons&ps::kUp)!=0);
  if(held && held==navPrevious){if(++navHold>=20 && (navHold-20)%5==0)direction=held;}else navHold=0;navPrevious=held;
  const int category=int(Press(window,'W',ps::kR1))-int(Press(window,'Q',ps::kL1));
  if(direction || category){const int cat=(groups[selected].category+category+4)%4;std::vector<size_t> candidates;for(size_t i=0;i<groups.size();++i)if(groups[i].category==cat)candidates.push_back(i);
   if(!candidates.empty()){auto it=std::find(candidates.begin(),candidates.end(),selected);size_t index=it==candidates.end()?0:size_t(it-candidates.begin());if(direction)index=size_t((int(index)+direction+int(candidates.size()))%int(candidates.size()));selected=candidates[index];variant=0;dirty=true;}}
  const int delta=int(Press(window,gt2::keys::kRight,ps::kRight))-int(Press(window,gt2::keys::kLeft,ps::kLeft));
  if(delta){variant=(variant+delta+int(groups[selected].variants.size()))%int(groups[selected].variants.size());dirty=true;}
  if(Press(window,'T',ps::kSelect)){time=!time;dirty=true;}
  if(Press(window,'E',ps::kR2)){SetRaceOpponentCount(gt2::shell::StepOpponentCount(RaceOpponentCount(),1),true);dirty=true;}
  const auto& track=groups[selected].variants[size_t(variant)];
  const int grid = gt2::shell::Gt4GridSize(time,RaceOpponentCount());
  if(grid!=lastGrid){dirty=true;lastGrid=grid;}
  const std::string pageMode=time?"time":grid<=6?"race":"race"+std::to_string(grid);
  remembered={groups[selected].id,variant,time};
  if(dirty){
   const auto page=[&](const std::string& id){return pack/"menu"/(id+"-"+pageMode+".png");};
   std::filesystem::path label;
   if(!time && track.cars==2 && !gridTemplate.empty() && std::filesystem::is_regular_file(page(gridTemplate)))label=page(gridTemplate);
   UploadPage(renderer,page(track.id),label);
   changedAt=window.Field();dirty=false;std::printf("GT4 catalog: selected %s mode=%s category=%d\n",track.id.c_str(),time?"time":"race",groups[selected].category);}
  if(Press(window,gt2::keys::kReturn,ps::kCross)){
   // Present the selected card before loading; use the same window and arcade disc.
   window.EndFrame(Page(renderer,1));
   RaceData data;DataOptions source;LoadModRaceTrack(disc,vol,(pack/"tracks"/("gt4_"+track.id+".json")).string(),"gt4_"+track.id,source,data);
   const size_t count=size_t(grid);BuildCarRecords(vol,car,1,pack.string(),data);if(!data.paints.empty())data.paints[0]=uint32_t(paint);
   // One advancing stream per process; a new Start draws a new field, unlike a replay/restart.
   static uint32_t fieldSeed=uint32_t(std::chrono::high_resolution_clock::now().time_since_epoch().count());
   fieldSeed=fieldSeed*1664525u+1013904223u;
   AppendArcadeOpponents(vol,data,count,level,carClass,fieldSeed,RaceOpponentSource());
   data.gridSlots=gt2::shell::Gt4GridSlots(grid);
   RaceOptions race=options.race;race.laps=time?99:2;race.countdown=!time;RaceViewConfig view=options.view;view.hudMode=2;
   if(const char* frames=std::getenv("GT2_GT4_MENU_RACE_FRAMES")){view.shotFrames=std::max(1,std::atoi(frames));if(const char* shot=std::getenv("GT2_GT4_MENU_RACE_SHOT"))view.shotPath=shot;}
   Panels panels(renderer,disc,vol);RaceFlow flow;flow.title=track.name+(time?" - Time Attack":" - GT4 Arcade");flow.pauseExitEnds=true;flow.raceEndMode=4;flow.callerHandlesResults=true;flow.replayBeforeExit=!time;
   const auto names=gt2::CarInfoDirectory::Load(vol);
   for(const auto& id:data.carIds){
    const auto* info=names.Find(gt2::PackCarId(id));
    flow.carNames.push_back(info && !info->rawName.empty()?info->rawName:id);
   }
   std::printf("GT4 catalog: race %s cars=%zu selectedCar=%s mode=%s\n",track.id.c_str(),count,car.c_str(),time?"time":"race");
   window.AddScript(std::to_string(window.Field()+1)+":enter");
   window.EnableNativeMenu(true);
   try {
    const auto result=RunRaceView(window,&panels,disc,vol,data,count,race,view,&flow);
    std::printf("GT4 catalog: return %s exit=%d; arcade career untouched\n",track.id.c_str(),int(result.exit));raceError.clear();
   } catch(const std::exception& e) {raceError=e.what();std::fprintf(stderr,"GT4 race: %s\n",raceError.c_str());}
   if(window.Closed())break;vrHints.Upload();window.EnableNativeMenu(false);window.SetDrivingActive(false);window.BlockMenuInputUntilRelease();window.ResetPacing();dirty=true;continue;
  }
  const float fade=std::min(1.f,.70f+float(window.Field()-changedAt)*.06f);
  auto items=Page(renderer,fade);
  if(VrMode()) {
   vrHints.Clear();vrHints.Box(0,424,512,56,0x10181d);
   vrHints.Text(8,428,"Left stick: course / variant   Y: category");
   vrHints.Text(8,444,"Right trigger: grid   Left stick click: mode");
   vrHints.Text(8,460,"A: race   B: back to GT2   Cars: "+std::to_string(grid));vrHints.Append(renderer.AspectRatio(),items);
  }
  if(!raceError.empty()){
   vrHints.Clear();vrHints.Box(0,360,512,64,0x10181d);
   vrHints.Text(8,368,"Race could not start:");
   for(size_t i=0;i<raceError.size() && i<150;i+=50)vrHints.Text(8,384+int(i/50)*14,raceError.substr(i,50));
   vrHints.Append(renderer.AspectRatio(),items);
  }
  window.EndFrame(items);
 }
 std::printf("GT4 catalog: leave; selection preserved %s\n",remembered.group.c_str());
}
}
