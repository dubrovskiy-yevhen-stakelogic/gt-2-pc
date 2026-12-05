#include "game/arcade/expanded_garage.h"
#include "gt2formats/authored_cockpit_catalogue.h"
#include "game/arcade/arcade_setup.h"
#include "game/arcade/arcade_menus.h"
#include "game/arcade/arcade_car_page.h"
#include "game/career/cheats.h"
#include "gt2vfs/gtfs.h"
#include "gt2formats/exe_profile.h"
#include "gt2formats/car_info.h"
#include <cstring>
#include <filesystem>
#include <iostream>
#include <set>
using namespace gt2;
static void Check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
int main(int argc,char** argv){try {
    if(argc!=3&&argc!=4)throw std::runtime_error("disc output-under-work");
    const auto output=std::filesystem::absolute(argv[2]).lexically_normal();
    const auto rel=output.lexically_relative(std::filesystem::absolute("work"));
    if(rel.empty() || *rel.begin()=="..")throw std::runtime_error("output must be under work");
    std::filesystem::create_directories(output);
    DiscImage disc(argv[1]);GtfsVolume vol(disc);SetActiveProfile(ProfileOf(disc));
    if(!ArcadeFlow())SetCombinedArcadeFlow(true); // a Simulation disc: the arcade menus of its combined flow
    auto data=career::CareerData::Load(disc,vol); data.strict=false;
    auto initial=std::make_unique<career::GarageBlock>(); initial->currentCar=-1;
    career::TuneSheet sheet{};std::array<uint8_t,0x230> scratch{};
    const auto catalogue=career::CheatCatalogue(data);
    Check(catalogue.size()>100,"catalogue must exercise expanded slots");
    const auto& first=data.cars.At(catalogue.front());
    Check(career::BuyCar(*initial,first.carId,first.paintIds[0],0,data,sheet,{scratch.data()})==1,"initial car");
    initial->cars[0].value=123456; // preserve existing ownership bytes, including tuning/value
    const auto original=*initial;
    const auto all=arcade::AddAllArcadeCars(std::span(reinterpret_cast<const uint8_t*>(initial.get()),sizeof(*initial)),data);
    Check(std::memcmp(initial.get(),&original,sizeof(original))==0,"retail save mutated");
    Check(std::memcmp(all.data()+4,&original.cars[0],sizeof(career::GarageCar))==0,"existing car lost");
    Check(arcade::ExpandedGarageCount(all)==int(catalogue.size()),"missing catalogue cars");
    Check(arcade::AddAllArcadeCars(all,data)==all,"duplicate cheat is not idempotent");
    auto tuned=all;auto& last=arcade::ExpandedGarageCar(tuned,int(catalogue.size()-1));last.value=765432;
    Check(arcade::GarageSummary(tuned).size()==catalogue.size(),"garage menu truncates cars");
    arcade::ArcadeRaceSetup setup;
    auto* selection=setup.menuRegion.data()+arcade::kSelectionAddress-arcade::kMenuRegionAddress;
    selection[arcade::Sel::kMode]=6;
    const int16_t garage=0,index=int16_t(catalogue.size()-1);
    const uint32_t garageFlag=1;
    std::memcpy(selection+arcade::Sel::kGarage,&garage,2);
    std::memcpy(selection+arcade::Sel::kGarageSlot,&index,2);
    std::memcpy(selection+arcade::Sel::kGarageFlag,&garageFlag,4);
    arcade::RebuildGarageEntry(setup,tuned,data);
    uint32_t racedCar;std::memcpy(&racedCar,setup.raceBlock.data()+0x5C,4);
    Check(racedCar==last.modelId,"last expanded car cannot enter race");
    // A Rally garage car without the dirt compound keeps its tyres: the original writes the empty slot's 0xFFFF
    // into the configuration and then reads a row outside the tyre table.
    int withoutDirt=-1,withDirt=-1;
    for(int i=0;i<arcade::ExpandedGarageCount(tuned);++i){
        const bool has=career::PartRow(data.tables,0x2D,arcade::ExpandedGarageCar(tuned,i).carId)>=0;
        if(has&&withDirt<0)withDirt=i;
        if(!has&&withoutDirt<0)withoutDirt=i;
    }
    Check(withoutDirt>=0&&withDirt>=0,"rally tyre fixtures missing");
    auto rallyEntry=[&](int which){
        auto block=tuned;
        const auto before=arcade::ExpandedGarageCar(block,which);
        arcade::ArcadeRaceSetup rallySetup;
        auto* s=rallySetup.menuRegion.data()+arcade::kSelectionAddress-arcade::kMenuRegionAddress;
        s[arcade::Sel::kMode]=6;
        const int16_t g=0,i=int16_t(which);const uint32_t flag=1,rally=1;
        std::memcpy(s+arcade::Sel::kGarage,&g,2);std::memcpy(s+arcade::Sel::kGarageSlot,&i,2);
        std::memcpy(s+arcade::Sel::kGarageFlag,&flag,4);std::memcpy(s+arcade::Sel::kWord2CC,&rally,4);
        arcade::RebuildGarageEntry(rallySetup,block,data);
        const auto& after=arcade::ExpandedGarageCar(block,which);
        const int32_t dirt=career::PartRow(data.tables,0x2D,after.carId);
        if(dirt>=0)Check(after.config.tyresFront==uint16_t(dirt)&&after.config.tyresRear==uint16_t(dirt),"rally car missed its dirt tyres");
        else Check(after.config.tyresFront==before.config.tyresFront&&after.config.tyresRear==before.config.tyresRear,"car without dirt tyres changed tyres");
        uint32_t raced;std::memcpy(&raced,rallySetup.raceBlock.data()+0x5C,4);
        Check(raced==after.modelId,"rally garage car cannot enter race");
    };
    rallyEntry(withoutDirt);
    rallyEntry(withDirt);
    const auto path=(output/"test.arcade-garage").string();arcade::SaveArcadeGarage(path,tuned);
    Check(arcade::ReadArcadeGarage(path)==tuned,"expanded garage reload lost tuning");
    auto corrupt=career::ReadFileBytes(path);corrupt.back()^=1;career::WriteFileBytes(path+".bad",corrupt);
    bool rejected=false;try{(void)arcade::ReadArcadeGarage(path+".bad");}catch(...){rejected=true;}
    Check(rejected,"corrupt save accepted");
    rejected=false;try{(void)arcade::ExpandedGarageCount(std::span(all).first(100));}catch(...){rejected=true;}
    Check(rejected,"truncated garage accepted");
    // Exercise the actual menu cheat, including its lazily loaded Arcade data.
    auto menuAssets=arcade::ArcadeMenuAssets::Load(disc,vol);
    // Inspect emitted glyph bounds for every purchasable record, rather than
    // accepting a screenshot whose first page happens to contain short names.
    size_t shortened=0, textualLogos=0;
    arcade::ArcNameLogo logo;
    const auto fontVram=menuAssets.vram;
    for(const auto catalogueIndex:catalogue) {
        const auto id=data.cars.At(catalogueIndex).carId;
        const auto name=menuAssets.CarName(id);
        Check(!name.empty(),"garage name is blank");
        for(int available:{140,155,170}) {
            const auto& font=menuAssets.FontAt(0x801234D0u);
            const auto fitted=arcade::FitText(font,name,available);
            shortened+=fitted!=name;
            std::vector<HudFontSprite> glyphs;
            font.Text(fitted,0,0,1,glyphs);
            Check(!glyphs.empty(),"garage name has no printable glyphs");
            for(const auto& g:glyphs)Check(g.x>=0 && g.x+g.w<=available,"name overlaps power column");
        }
        logo.Set(menuAssets,menuAssets.vram,-1,id);
        // Logo TIM uploads share VRAM with menu fonts. Width checks alone
        // cannot catch erased glyphs after switching a showroom car.
        MenuOtSlot nameSlot;arcade::TextCtx nameContext;
        nameContext.ot=&nameSlot;nameContext.font=&menuAssets.FontAt(0x801234D0u);nameContext.colour=0x808080;
        arcade::DrawText(nameContext,arcade::FitText(*nameContext.font,name,170),10,30,1);
        std::vector<MenuPrim> namePrimitives;nameSlot.Emit(namePrimitives,0);
        MenuCanvas expectedName,actualName;
        for(const auto& primitive:namePrimitives){expectedName.Draw(fontVram,primitive);actualName.Draw(menuAssets.vram,primitive);}
        Check(expectedName.Rgba()==actualName.Rgba(),"logo upload corrupted garage font");
        if(!logo.textNames[size_t(logo.slot)].empty()) {
            ++textualLogos;
            Check(logo.textNames[size_t(logo.slot)]==name,"missing logo selected another car");
            for(const unsigned char ch:name)if(ch!=' ') {
                std::vector<HudFontSprite> glyphs;logo.textFont->Glyph(ch,0,60,glyphs);
                Check(!glyphs.empty(),"fallback title font is missing a character");
                MenuOtSlot glyphSlot;arcade::TextCtx glyphContext;
                glyphContext.ot=&glyphSlot;glyphContext.font=logo.textFont;glyphContext.colour=0x808080;
                arcade::DrawGlyph(glyphContext,ch,100,60);
                std::vector<MenuPrim> glyphPrimitives;glyphSlot.Emit(glyphPrimitives,0);
                MenuCanvas glyphCanvas;for(const auto& p:glyphPrimitives)glyphCanvas.Draw(menuAssets.vram,p);
                const auto pixels=glyphCanvas.Rgba();size_t visible=0;
                for(size_t k=0;k<pixels.size();k+=4)visible+=pixels[k]||pixels[k+1]||pixels[k+2];
                Check(visible>0,"fallback title glyph has no visible pixels");
            }
            MenuOtSlot slot;logo.Draw(slot,id,256,100,128,false);
            std::vector<MenuPrim> primitives;slot.Emit(primitives,0);
            Check(!primitives.empty(),"fallback title did not render");
            for(const auto& p:primitives)for(int k=0;k<4;++k)
                Check(p.x[k]>=116 && p.x[k]<=396,"fallback title exceeds page width");
        }
    }
    Check(shortened>0,"long-name regression fixture not exercised");
    // A deliberately missing logo must never reuse the previous cached TIM.
    const auto absent=PackCarId("zzzzz");logo.Set(menuAssets,menuAssets.vram,-1,absent);
    Check(logo.textNames[size_t(logo.slot)]==menuAssets.CarName(absent),"stale cached logo");
    std::cout<<"Name layout: "<<catalogue.size()<<" cars, "<<textualLogos<<" textual titles, "<<shortened<<" bounded labels\n";
    auto arcadeData=ArcadeData::Load(vol);auto cars=CarInfoDirectory::Load(vol);
    auto state=career::NewCareer({});
    const auto stateBytes=career::CareerStateBytes(state);
    arcade::ArcadeMenus menus(menuAssets,arcadeData,cars,stateBytes);
    menus.SetExpandedGaragePath((output/"menu.arcade-garage").string());menus.Reset();
    std::cout<<menus.AddAllCarsToGarage()<<'\n';
    Check(arcade::ExpandedGarageCount(menus.GarageBlock(0))==int(catalogue.size()),"menu cheat missed cars");
    Check(std::equal(stateBytes.begin(),stateBytes.end(),menus.Career().begin()),"menu cheat changed retail career");
    const auto filled=std::vector<uint8_t>(menus.GarageBlock(0).begin(),menus.GarageBlock(0).end());
    (void)menus.AddAllCarsToGarage();
    Check(std::equal(filled.begin(),filled.end(),menus.GarageBlock(0).begin()),"menu cheat duplicated cars");
    {
        auto importedState=career::NewCareer({});importedState.garage.count=151;importedState.garage.currentCar=150;
        auto source=filled;
        for(int i=0;i<151;++i) career::GarageCarAt(importedState.garage,i)=arcade::ExpandedGarageCar(source,i);
        const auto packed=career::CareerStateBytes(importedState);
        arcade::ArcadeMenus imported(menuAssets,arcadeData,cars,packed);
        Check(arcade::ExpandedGarageCount(imported.GarageBlock(0))==151,"Simulation overflow missing in Arcade");
        arcade::ExpandedGarageCar(imported.MutableGarageBlock(0),150).value=123456;
        const auto changed=std::vector<uint8_t>(imported.Career().begin(),imported.Career().end());
        imported.SetCareer(changed);
        Check(arcade::ExpandedGarageCar(imported.MutableGarageBlock(0),150).value==123456,"Arcade changes to Simulation overflow lost");
        Check(std::equal(packed.begin()+0x3c74+0x4014,packed.begin()+career::kSavedStateSize,changed.begin()+0x3c74+0x4014),"Arcade changed money or current car");
    }
    if(argc==4){
        gt4ModelSetRoot=argv[3];const auto models=AuthoredCockpitCars();Check(models.size()>1,"restored authored cockpit set missing");
        auto filterGarage=filled;
        int expected=-1;for(int slot=0;slot<arcade::ExpandedGarageCount(filled);++slot)
            if(models.contains(arcade::ExpandedGarageCar(filterGarage,slot).modelId)){expected=slot;break;}
        Check(expected>=0,"garage has no authored cockpit cars");
        arcade::ArcadeCarPage page(menuAssets,arcadeData,cars);page.EnterGarage(0,false,filled,false,0,menuAssets.vram);
        Check(page.ToggleCockpitFilter(),"Arcade filter did not activate");
        std::array<uint8_t,0x1000> filteredSelection{};std::vector<int> sounds;arcade::TextCtx context;MenuListPad idle{};
        for(int n=0;n<90;++n)page.UpdateGarage(&idle,filteredSelection.data(),sounds,menuAssets.vram,context);
        MenuListPad choose{};choose.pressed=menu_list_pad::kCross;page.UpdateGarage(&choose,filteredSelection.data(),sounds,menuAssets.vram,context);
        int16_t slot=-1;std::memcpy(&slot,filteredSelection.data()+arcade::Sel::kGarageSlot,2);
        Check(slot==expected,"Arcade filter selected a different original garage slot");
        Check(std::equal(filled.begin(),filled.end(),menus.GarageBlock(0).begin()),"Arcade filter changed garage bytes");
        std::cout<<"Arcade cockpit filter: original slot "<<slot<<", garage bytes preserved\n";
    }
    std::cout<<"Arcade garage passed: "<<catalogue.size()<<" cars; retail save preserved, repeat, slot > 100, reload and CRC verified\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
