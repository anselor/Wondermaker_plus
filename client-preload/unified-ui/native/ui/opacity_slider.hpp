// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// OpacitySlider: a filament colour's opacity, Clear (00) at the left end to
// Solid (FF) at the right. One row, `height` px tall:
//   readout  - "Clear · 0%", "Translucent · 50%", "Solid · 100%" over the track
//   Clear    - end label left of the track; Solid right of it
//   track    - 16 px, the colour fading in over the grey checker
//   ticks    - snap marks under the track at 00, 80 and FF
//   thumb    - 40 px circle (about 5.5 mm); the touch area is 64 px tall and
//              runs 24 px past each end of the track
// Press or drag anywhere on the touch area to set the value; within 8 of a
// snap mark it takes the mark. changed(alpha,false) follows each new value
// while dragging and changed(alpha,true) the release.
#include "lv.hpp"
#include "../filament_appearance.hpp"
#include "../stock_dialog_backdrop.hpp"
#include "../../filament_colour.hpp"
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>
namespace wmp_ui { namespace native {
class OpacitySlider {
public:
 static constexpr int height=80,label_w=80,label_gap=28,readout_h=28,track_y=40,track_h=16,thumb=40,touch_h=64,touch_extra=24;
 static constexpr unsigned snap_range=8;
 std::function<void(unsigned,bool)> changed;
 OpacitySlider()=default;OpacitySlider(const OpacitySlider&)=delete;OpacitySlider&operator=(const OpacitySlider&)=delete;
 // Its objects may outlive it: they stop calling back.
 ~OpacitySlider(){
  for(auto*p:objects_)if(lv::valid(p)){
   while(lv::fn<bool(*)(void*,void(*)(void*))>(lv_obj_remove_event_cb)(p,&lv::member_event<OpacitySlider,&OpacitySlider::deleted>)){}
   while(lv::fn<bool(*)(void*,void(*)(void*))>(lv_obj_remove_event_cb)(p,&lv::member_event<OpacitySlider,&OpacitySlider::touched>)){}
  }
 }
 bool active()const{return lv::valid(touch_);}
 void*touch_area()const{return touch_;}
 void*thumb_object()const{return thumb_;}
 void*readout()const{return readout_;}
 // The value a press at `offset` px from the track's left end gives.
 unsigned value_at(int offset)const{
  if(track_w_<=1)return alpha_;
  const int clamped=offset<0?0:offset>track_w_?track_w_:offset;
  return snapped(unsigned((clamped*255+track_w_/2)/track_w_));
 }
 static unsigned snapped(unsigned value){
  for(unsigned mark:{kFilamentClear,kFilamentTranslucent,kFilamentSolid})if(unsigned(std::abs(int(value)-int(mark)))<=snap_range)return mark;
  return value;
 }
 static std::string readout_text(unsigned alpha){
  const std::string word=alpha==kFilamentClear?"Clear":alpha>=kFilamentSolid?"Solid":"Translucent";
  return word+" · "+std::to_string((alpha*100+127)/255)+"%";
 }
 // A row across `width` px at (x, y) of `parent`.
 bool create(void*parent,int x,int y,int width,std::uint32_t rgb,unsigned alpha){
  close();if(!lv::valid(parent)||width<2*(label_w+label_gap)+64)return false;
  parent_=parent;x_=x;track_x_=x+label_w+label_gap;track_w_=width-2*(label_w+label_gap);track_top_=y+track_y;
  readout_=label(parent,"",track_x_,y,track_w_,readout_h,1);
  clear_=label(parent,"Clear",x,track_top_+track_h/2-13,label_w,26,0);
  solid_=label(parent,"Solid",track_x_+track_w_+label_gap,track_top_+track_h/2-13,label_w,26,0);
  track_=box(parent,track_x_,track_top_,track_w_,track_h);
  if(!readout_||!clear_||!solid_||!track_)return fail();
  clip_appearance(track_,track_h/2);
  for(unsigned mark:{kFilamentClear,kFilamentTranslucent,kFilamentSolid}){
   auto*tick=box(parent,track_x_+int(mark)*track_w_/255-1,track_top_+track_h+4,3,8);if(!tick)return fail();
   lv::background(tick,0xffbbbbbbU);
  }
  touch_=box(parent,track_x_-touch_extra,track_top_+track_h/2-touch_h/2,track_w_+2*touch_extra,touch_h);
  thumb_=box(parent,0,track_top_+track_h/2-thumb/2,thumb,thumb);
  if(!touch_||!thumb_)return fail();
  lv::fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(touch_,2|8192);      // CLICKABLE, PRESS_LOCK
  lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(touch_,0x300);     // no scroll chaining
  for(int code:{1,2,3,8})if(!lv::on_event<OpacitySlider,&OpacitySlider::touched>(touch_,code,this))return fail();
  lv::background(thumb_,0xffffffffU);lv::style_value(thumb_,lv_obj_set_style_radius,thumb/2);
  lv::style_value(thumb_,lv_obj_set_style_border_width,3);
  lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_border_color)(thumb_,lv::theme::accent,0);
  rgb_=rgb;alpha_=alpha>kFilamentSolid?kFilamentSolid:alpha;
  colour(rgb);show_value();return true;
 }
 // Deletes the row. Its objects are forgotten as soon as LVGL deletes any of
 // them (the page going away), so a later close() never deletes an object
 // that has since reused a freed address.
 void close(){
  const auto objects=objects_;forget();
  for(auto*p:objects)if(lv::valid(p))lv::fn<void(*)(void*)>(lv_obj_del)(p);
 }
 unsigned alpha()const{return alpha_;}
 void set(unsigned alpha){alpha_=alpha>kFilamentSolid?kFilamentSolid:alpha;if(active())show_value();}
 // The colour the track fades in: tiles are made once and recoloured.
 void colour(std::uint32_t rgb){
  rgb_=rgb;if(!lv::valid(track_))return;
  const auto tiles=checker_tiles([&](int at){return AppearanceStop{rgb,unsigned(at*255/(track_w_>1?track_w_-1:1))};},track_w_,track_h);
  if(track_tiles_.size()!=tiles.size()){
   lv::fn<void(*)(void*)>(lv_obj_clean)(track_);track_tiles_.clear();
   for(const auto&t:tiles){auto*tile=box(track_,t.x,t.y,t.w,t.h,false);if(!tile)return;track_tiles_.push_back(tile);}
  }
  for(std::size_t i=0;i<tiles.size();++i)lv::background(track_tiles_[i],tiles[i].colour);
 }
private:
 void*parent_=nullptr,*readout_=nullptr,*clear_=nullptr,*solid_=nullptr,*track_=nullptr,*touch_=nullptr,*thumb_=nullptr;
 std::vector<void*> objects_,track_tiles_;
 int x_=0,track_x_=0,track_w_=0,track_top_=0;std::uint32_t rgb_=0;unsigned alpha_=kFilamentSolid;
 bool fail(){close();return false;}
 void forget(){objects_.clear();track_tiles_.clear();parent_=readout_=clear_=solid_=track_=touch_=thumb_=nullptr;track_w_=0;}
 void deleted(void*){forget();}
 void*label(void*parent,const std::string&text,int x,int y,int w,int h,int align){
  auto*l=lv::fn<void*(*)(void*)>(lv_label_create)(parent);if(!l)return nullptr;
  objects_.push_back(l);lv::on_event<OpacitySlider,&OpacitySlider::deleted>(l,lv::event_delete,this);lv::place(l,x,y,w,h);lv::caption(l,text,lv::theme::font_action);
  if(align)lv::style_value(l,lv_obj_set_style_text_align,2); // LV_TEXT_ALIGN_CENTER
  return l;
 }
 void*box(void*parent,int x,int y,int w,int h,bool owned=true){
  auto*b=lv::fn<void*(*)(void*)>(lv_obj_create)(parent);if(!b)return nullptr;
  if(owned){objects_.push_back(b);lv::on_event<OpacitySlider,&OpacitySlider::deleted>(b,lv::event_delete,this);}
  stock_dialog_backdrop(b);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(b,2);lv::place(b,x,y,w,h);
  return b;
 }
 void show_value(){
  lv::text(readout_,readout_text(alpha_));
  lv::fn<void(*)(void*,int,int)>(lv_obj_set_pos)(thumb_,track_x_+int(alpha_)*track_w_/255-thumb/2,track_top_+track_h/2-thumb/2);
 }
 void touched(void*event){
  if(lv::event_target(event)!=touch_||!lv::shown_chain(touch_))return;
  const int code=lv::event_code(event);
  if(code==3||code==8){if(changed)changed(alpha_,true);return;}
  short point[2]={0,0},area[4]={0,0,0,0};
  lv::fn<void(*)(void*,void*)>(lv_indev_get_point)(lv::fn<void*(*)()>(lv_indev_get_act)(),point);
  lv::fn<void(*)(void*,void*)>(lv_obj_get_coords)(track_,area);
  const unsigned value=value_at(point[0]-area[0]);
  if(value==alpha_)return;
  set(value);if(changed)changed(alpha_,false);
 }
};
}}
