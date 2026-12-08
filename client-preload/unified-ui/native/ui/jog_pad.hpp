// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// JogPad: Tools page widgets for moving filament on the selected head: the
// "Distance (mm)" step selector (ids "step:<mm>") and the Retract/Extrude
// buttons with their chevrons. Only construction lives here; the owner keeps
// captions for busy states, enabled states, the jog queue and Stop.
#include "lv.hpp"
#include <array>
#include <cstdint>
#include <string>
namespace wmp_ui { namespace native {
struct JogPad{
 static const std::array<int,4>&steps(){static const std::array<int,4> values{{1,10,25,50}};return values;}
 // "Extrude\n10 mm"
 static std::string feed_caption(const std::string&verb,int step){return verb+"\n"+std::to_string(step)+" mm";}
 // Step selector at (x,y) across `width`. While filament service holds the
 // head, its summary replaces the selector.
 template<class Host>
 static void step_row(Host&host,int step,int x,int y,int width,bool held,const std::string&held_caption){
  host.label("distance","Distance (mm)",x,y,width,24);
  host.visible("distance",!held);
  host.label("filament-service",held_caption,x,y,width,64);
  host.visible("filament-service",held);
  for(std::size_t col=0;col<steps().size();++col){
   const int value=steps()[col];
   const auto id="step:"+std::to_string(value);
   host.button(id,std::to_string(value),x+int(col)*(width/4),y+24,width/4-6,52);
   host.selection(id,step==value);
   host.visible(id,!held);
  }
 }
 // A feed button (134x74 by default). The vector chevron is independent of
 // the caption font and centred on the full touch target; its static points
 // outlive LVGL's retained point pointer.
 template<class Host>
 static void feed(Host&host,const std::string&id,const std::string&text,int x,int y,bool retract,int w=134,int h=74){
  host.button(id,text,x,y,w,h);
  auto widgets=host.widgets(id);auto*object=widgets.first;auto*caption=widgets.second;
  lv::font(caption,lv::theme::font_body);
  lv::fn<void(*)(void*,int,int)>(lv_obj_set_size)(caption,w-12,40);
  lv::fn<void(*)(void*,int,int,int)>(lv_obj_align)(caption,1,6,(h-40)/2+(retract?10:-10));
  auto*chevron=lv::fn<int(*)(void*)>(lv_obj_get_child_cnt)(object)>1
   ?lv::fn<void*(*)(void*,int)>(lv_obj_get_child)(object,1):nullptr;
  if(!chevron){
   chevron=lv::fn<void*(*)(void*)>(lv_line_create)(object);
   lv::fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_line_width)(chevron,3,0);
   lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_line_color)(chevron,lv::theme::text,0);
  }
  struct Point{std::int16_t x,y;};
  static const Point up[]={{0,10},{16,0},{32,10}},down[]={{0,0},{16,10},{32,0}};
  lv::fn<void(*)(void*,const Point*,std::uint16_t)>(lv_line_set_points)(chevron,retract?up:down,3);
  lv::fn<void(*)(void*,int,int)>(lv_obj_set_pos)(chevron,(w-32)/2,retract?8:h-18);
 }
};
}}
