#pragma once
#include <string>
#include "arcade_mode.h"
namespace gt2game {
class GameWindow;
bool HasGt4TrackMenu(const std::string& pack);
void RunGt4TrackMenu(GameWindow& window,const gt2::DiscImage& disc,const gt2::GtfsVolume& vol,const ArcadeModeOptions& options,const std::string& car,int paint,int level=0,char carClass='A');
}
