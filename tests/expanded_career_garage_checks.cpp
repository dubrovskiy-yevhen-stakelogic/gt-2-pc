#include "game/career/cheats.h"
#include "game/career/tuning.h"
#include "game/career/campaign_storage.h"
#include "game/shell/title_transfer.h"
#include "gt2vfs/gtfs.h"
#include <chrono>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
using namespace gt2::career;
static void Check(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
int main(int argc,char** argv) {
    try {
        auto save=std::make_unique<CareerSave>();
        save->state=NewCareer({}); save->header.resize(0x200);save->header[0]='S';save->header[1]='C';
        auto& g=save->state.garage;
        GarageCar car{};
        for(int i=0;i<100;++i) {car.carId=uint32_t(i+1);Check(AddPreparedCar(g,car)==1,"retail 100 slots");}
        Check(AddPreparedCar(g,car)==0,"retail limit");
        const auto dir=std::filesystem::temp_directory_path()/("gt2-expanded-garage-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directory(dir);
        const auto path=(dir/"card.mcd").string();SaveCareer(path,*save);const auto original=ReadFileBytes(path);
        Check(original.size()==128*1024,"retail card size unchanged");
        auto legacy=std::make_unique<CareerSave>(LoadCareer(path));
        Check(CareerStatesEqual(legacy->state,save->state),"old save loads without conversion");
        SaveCareer(path,*legacy);Check(ReadFileBytes(path)==original,"old save remains byte-identical");
        gt2::pc::expandedGarage=true;
        for(int i=100;i<4096;++i) {car.carId=uint32_t(i+1);car.value=i*17;car.paint=uint32_t(i%6);car.config.flags=uint8_t(i);Check(AddPreparedCar(g,car)==1,"expanded slot");}
        Check(AddPreparedCar(g,car)==0 && g.count==4096,"expanded upper bound");
        auto independent=std::make_unique<CareerSave>(*save);
        GarageCarAt(independent->state.garage,4095).value=777;
        Check(GarageCarAt(g,4095).value!=777,"candidate copy cannot mutate original overflow");
        SelectCar(g,4095); const auto selected=GarageCarAt(g,4095);
        gt2::pc::expandedGarage=false;
        Check(CanBuy(g,0)==-2 && AddPreparedCar(g,car)==0,"OFF blocks purchases without truncation");
        Check(g.count==4096 && std::memcmp(&selected,&GarageCarAt(g,g.currentCar),sizeof(car))==0,"OFF preserves selection and configuration");
        SaveCareer(path,*save);
        Check(ReadFileBytes(path+".before-expanded-garage.bak")==original,"original backup");
        auto truncated=ReadFileBytes(path);truncated.resize(128*1024);
        bool missing=false;try{(void)LoadCareerFromCard(truncated);}catch(const std::exception&){missing=true;}Check(missing,"missing extension cannot silently drop cars");
        auto unrelated=ReadFileBytes(path);unrelated[127*1024]=123;
        auto unrelatedSave=std::make_unique<CareerSave>(LoadCareerFromCard(unrelated));
        Check(unrelatedSave->state.garage.count==4096,"unrelated card data does not invalidate career extension");
        auto loaded=std::make_unique<CareerSave>(LoadCareer(path));
        Check(loaded->CrcOk() && gt2::career::CareerStatesEqual(save->state, loaded->state),"4096 cars roundtrip with cheat OFF");
        for(int i:{0,99,100,499,4095}) {SelectCar(g,int16_t(i));Check(GarageCarAt(g,g.currentCar).carId==uint32_t(i+1),"car selection across boundary");}
        SelectCar(g,4095);MoveCar(g,4095,0);Check(g.currentCar==0 && GarageCarAt(g,0).carId==4096,"move selected extra car to top");
        MoveCar(g,0,4095);Check(g.currentCar==4095 && GarageCarAt(g,4095).carId==4096,"move selected car back across boundary");
        RemoveCar(g,99);Check(g.count==4095 && g.currentCar==4094 && GarageCarAt(g,99).carId==101,"remove shifts across native boundary");
        SaveCheat(path,*loaded,*save);loaded=std::make_unique<CareerSave>(LoadCareer(path));
        Check(gt2::career::CareerStatesEqual(save->state, loaded->state),"cheat save retains expanded cars");
        auto bytes=ReadFileBytes(path); bytes.back()^=1;const auto corrupt=(dir/"corrupt.mcd").string();WriteFileBytes(corrupt,bytes);
        bool refused=false;try{(void)LoadCareer(corrupt);}catch(const std::exception&){refused=true;}Check(refused,"damaged extension rejected");
        refused=false;try{SaveCareer(corrupt,*save);}catch(const std::exception&){refused=true;}Check(refused && ReadFileBytes(corrupt)==bytes,"damaged original never overwritten");
        const auto raw=(dir/"career.sav").string();SaveCareer(raw,*save);loaded=std::make_unique<CareerSave>(LoadCareer(raw));
        Check(gt2::career::CareerStatesEqual(save->state, loaded->state),"standalone save retains all cars");
        campaign::Replace(path,*save,*save);loaded=std::make_unique<CareerSave>(campaign::ReadPrevious(path));
        Check(gt2::career::CareerStatesEqual(save->state, loaded->state),"campaign backup retains expanded garage");
        if(argc>1) {
            gt2::DiscImage disc(argv[1]);gt2::GtfsVolume vol(disc);auto data=CareerData::Load(disc,vol);data.strict=false;
            const auto catalogue=CheatCatalogue(data);Check(!catalogue.empty(),"catalogue");
            auto real=std::make_unique<CareerSave>();real->state=NewCareer({});real->header=save->header;
            gt2::pc::expandedGarage=true;
            for(int i=0;i<103;++i) ApplyCheat(*real,&data,Cheat::AddCar,catalogue[size_t(i)%catalogue.size()]);
            SelectCar(real->state.garage,102);auto sheet=std::make_unique<TuneSheet>();
            LoadCarSheet(*sheet,GarageCarAt(real->state.garage,102),data.tables);
            gt2::pc::expandedGarage=false;SellCar(real->state.garage,100,data.tables);
            Check(real->state.garage.count==102 && real->state.garage.currentCar==101,"real catalogue selection and sale past 100");
            SaveCareer((dir/"real.mcd").string(),*real);
            gt2::pc::expandedGarage=true;
            ApplyCheat(*real,&data,Cheat::AddAllCars);
            const auto all=real->state.garage.count;
            Check(all>500 && all<=4096,"shared add-all cheat fills Simulation garage");
            ApplyCheat(*real,&data,Cheat::AddAllCars);
            Check(real->state.garage.count==all,"shared add-all cheat does not duplicate cars");
            std::cout<<"Real catalogue purchases, tuning and sale checked\n";
        }
        if(argc>2) {
            const auto oldBytes=ReadFileBytes(argv[2]);auto old=std::make_unique<CareerSave>(LoadCareer(argv[2]));
            Check(old->CrcOk(),"legacy fixture CRC");
            const auto copy=(dir/"legacy-copy.mcd").string();WriteFileBytes(copy,oldBytes);SaveCareer(copy,*old);
            Check(ReadFileBytes(copy)==oldBytes && ReadFileBytes(argv[2])==oldBytes,"real old save stays byte-identical and source untouched");
            std::cout<<"Legacy player save: byte-identical roundtrip\n";
        }
        gt2::pc::expandedGarage=false;
        std::cout<<"Expanded garage: 4096 slots, toggle, selection, move, sale, CRC, backup and reload checks passed\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
