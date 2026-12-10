// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// AppearanceMask: the appearance tiles of a filament identity (gradient,
// co-extrusion, and any colour that is not solid) in a rounded mask, drawn over a stock colour
// circle. Hidden for plain colours; the tiles are rebuilt only when the
// identity changes. The parent owns the mask.
#include "lv.hpp"
#include "../filament_appearance.hpp"
#include "../stock_dialog_backdrop.hpp"
#include "../../model.hpp"
#include <string>
#include <vector>
namespace wmp_ui { namespace native {
class AppearanceMask{
public:
 AppearanceMask()=default;AppearanceMask(const AppearanceMask&)=delete;AppearanceMask&operator=(const AppearanceMask&)=delete;
 // The mask may outlive this: it stops calling back.
 ~AppearanceMask(){if(lv::valid(mask_))lv::fn<bool(*)(void*,void(*)(void*))>(lv_obj_remove_event_cb)(mask_,&lv::member_event<AppearanceMask,&AppearanceMask::deleted>);}
 void*object()const{return mask_;}
 void render(void*parent,const Json&identity,int x,int y,int width,int height,int radius){
  const auto tiles=filament_appearance_tiles(identity,width,height);
  if(tiles.empty()){if(lv::valid(mask_))lv::hidden(mask_,true);return;}
  const auto key=Json{{"identity",identity},{"area",{x,y,width,height,radius}}}.dump();
  if(!lv::valid(mask_)||lv::parent(mask_)!=parent){
   mask_=lv::fn<void*(*)(void*)>(lv_obj_create)(parent);if(!mask_)return;
   // Forget the mask when LVGL deletes it with its parent: a freed address
   // can come back as another object.
   lv::on_event<AppearanceMask,&AppearanceMask::deleted>(mask_,lv::event_delete,this);
   stock_dialog_backdrop(mask_);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(mask_,2);
   lv::place(mask_,x,y,width,height);clip_appearance(mask_,radius);key_.clear();tiles_.clear();cells_.clear();
  }
  lv::hidden(mask_,false);
  if(key==key_)return;
  key_=key;lv::place(mask_,x,y,width,height);clip_appearance(mask_,radius);
  // Same cells, new colours (an opacity change): recolour in place.
  bool same=tiles.size()==cells_.size()&&tiles.size()==tiles_.size();
  for(std::size_t i=0;same&&i<tiles.size();++i)same=tiles[i].x==cells_[i].x&&tiles[i].y==cells_[i].y&&tiles[i].w==cells_[i].w&&tiles[i].h==cells_[i].h&&lv::valid(tiles_[i]);
  if(!same){
   lv::fn<void(*)(void*)>(lv_obj_clean)(mask_);tiles_.clear();cells_.clear();
   for(const auto&t:tiles){
    auto*tile=lv::fn<void*(*)(void*)>(lv_obj_create)(mask_);if(!tile){key_.clear();return;}
    stock_dialog_backdrop(tile);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(tile,2);
    lv::place(tile,t.x,t.y,t.w,t.h);tiles_.push_back(tile);cells_.push_back(t);
   }
  }
  for(std::size_t i=0;i<tiles.size();++i)lv::background(tiles_[i],tiles[i].colour);
 }
private:
 void deleted(void*event){if(lv::event_target(event)==mask_){mask_=nullptr;key_.clear();tiles_.clear();cells_.clear();}}
 void*mask_=nullptr;std::string key_;std::vector<void*> tiles_;std::vector<AppearanceTile> cells_;
};
}}
