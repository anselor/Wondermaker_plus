// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// HeadTabs: the head selector across the top of the Tools page, 48 px
// chips showing the stock circled head numbers of the Filament head filter
// (no caption text). Tab ids are "head:<index>"; the selected tab uses the
// vendor selected style and a mounted head's number is accent coloured.
#include "lv.hpp"
#include "filament_tile.hpp"
#include <string>
namespace wmp_ui { namespace native {
struct HeadTabs{
 static constexpr int y=30,height=48;
 template<class Host,class Mounted>
 static void build(Host&host,unsigned count,unsigned selected,int width,Mounted mounted){
  for(unsigned i=0;i<count;++i){
   const auto id="head:"+std::to_string(i);
   host.button(id,"",12+int(i)*(width-24)/4,y,(width-24)/4-8,height);
   host.selection(id,i==selected);
   host.icon(id,TileArt::head_icon_path(int(i)),TileArt::head_icon_size,mounted(i)?lv::theme::accent:0);
  }
 }
};
}}
