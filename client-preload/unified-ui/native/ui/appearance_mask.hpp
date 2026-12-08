// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// AppearanceMask: the appearance tiles of a filament identity (gradient,
// co-extrusion, translucent) in a rounded mask, drawn over a stock colour
// circle. Hidden for plain colours; the tiles are rebuilt only when the
// identity changes. The parent owns the mask.
#include "lv.hpp"
#include "../filament_appearance.hpp"
#include "../stock_dialog_backdrop.hpp"
#include "../../model.hpp"
#include <string>
namespace wmp_ui { namespace native {
class AppearanceMask{
public:
 void*object()const{return mask_;}
 void render(void*parent,const Json&identity,int x,int y,int width,int height,int radius){
  const auto tiles=filament_appearance_tiles(identity,width,height);
  if(tiles.empty()){if(lv::valid(mask_))lv::hidden(mask_,true);return;}
  const auto key=Json{{"identity",identity}}.dump();
  if(!lv::valid(mask_)||lv::parent(mask_)!=parent){
   mask_=lv::fn<void*(*)(void*)>(lv_obj_create)(parent);if(!mask_)return;
   stock_dialog_backdrop(mask_);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(mask_,2);
   lv::place(mask_,x,y,width,height);clip_appearance(mask_,radius);key_.clear();
  }
  lv::hidden(mask_,false);
  if(key==key_)return;
  key_=key;lv::fn<void(*)(void*)>(lv_obj_clean)(mask_);
  for(const auto&t:tiles){
   auto*tile=lv::fn<void*(*)(void*)>(lv_obj_create)(mask_);if(!tile)return;
   stock_dialog_backdrop(tile);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(tile,2);
   lv::place(tile,t.x,t.y,t.w,t.h);lv::background(tile,t.colour);
  }
 }
private:
 void*mask_=nullptr;std::string key_;
};
}}
