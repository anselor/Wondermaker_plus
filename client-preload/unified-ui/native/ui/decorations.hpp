// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Decorations: WM+ shapes drawn inside an object the view does not own (the
// stock Home button), kept by key so a later render reuses them. A request
// creates the object on first use, shows it and writes its geometry and
// colours. hide_all() hides every decoration before a render, so keys not
// requested again stay hidden. None of the shapes take taps.
//   box   - rectangle without theme styles, padding or border, radius 2
//   label - left-aligned text in the theme text colour
//   line  - two-point line at the parent's origin; the points are kept here
//           because LVGL reads them when drawing
// remove_children_of() deletes the decorations placed directly in an object;
// forget() drops every pointer without deleting (the host was deleted).
#include "lv.hpp"
#include <array>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
namespace wmp_ui { namespace native {
class Decorations{
public:
 Decorations()=default;
 Decorations(const Decorations&)=delete;
 Decorations&operator=(const Decorations&)=delete;
 bool owns(void*object)const{for(const auto&e:objects_)if(e.second==object)return true;return false;}
 // The decoration with this key, or null.
 void*find(const std::string&key)const{auto it=objects_.find(key);return it==objects_.end()?nullptr:it->second;}
 void hide_all(){for(const auto&e:objects_)if(lv::valid(e.second))lv::hidden(e.second,true);}
 // Throws when the object cannot be allocated.
 void*box(void*parent,const std::string&key,int x,int y,int w,int h,std::uint32_t rgb){
  auto&p=objects_[key];
  if(!lv::valid(p)){
   p=lv::fn<void*(*)(void*)>(lv_obj_create)(parent);if(!p)throw std::runtime_error("Decoration allocation failed");
   lv::fn<void(*)(void*,void*,unsigned)>(lv_obj_remove_style)(p,nullptr,0);
   for(unsigned f:{2U,16U})lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(p,f); // not CLICKABLE, not SCROLLABLE
   for(auto f:{lv_obj_set_style_pad_top,lv_obj_set_style_pad_bottom,lv_obj_set_style_pad_left,lv_obj_set_style_pad_right})lv::style_value(p,f,0);
  }
  lv::hidden(p,false);lv::place(p,x,y,w,h);
  lv::background(p,rgb);lv::style_value(p,lv_obj_set_style_opa,255);
  lv::style_value(p,lv_obj_set_style_border_width,0);lv::style_value(p,lv_obj_set_style_radius,2);
  return p;
 }
 void*label(void*parent,const std::string&key,const std::string&text,int x,int y,int w,int h){
  auto&p=objects_[key];
  if(!lv::valid(p)){p=lv::fn<void*(*)(void*)>(lv_label_create)(parent);if(!p)return nullptr;}
  lv::hidden(p,false);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(p,2);
  lv::place(p,x,y,w,h);
  lv::colour(p,lv::theme::text);lv::style_value(p,lv_obj_set_style_text_align,1);lv::text(p,text);
  return p;
 }
 void*line(void*parent,const std::string&key,int x1,int y1,int x2,int y2,std::uint32_t rgb,int width=1){
  auto&p=objects_[key];
  if(!lv::valid(p)){p=lv::fn<void*(*)(void*)>(lv_line_create)(parent);if(!p)return nullptr;}
  auto&points=points_[key];
  points={Point{short(x1),short(y1)},Point{short(x2),short(y2)}};
  lv::hidden(p,false);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(p,2);
  lv::fn<void(*)(void*,int,int)>(lv_obj_set_pos)(p,0,0);
  lv::style_value(p,lv_obj_set_style_line_width,width);
  lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_line_color)(p,rgb,0);
  lv::fn<void(*)(void*,const Point*,std::uint16_t)>(lv_line_set_points)(p,points.data(),2);
  return p;
 }
 void remove_children_of(void*parent){
  for(const auto&e:objects_)if(lv::valid(e.second)&&lv::parent(e.second)==parent)lv::fn<void(*)(void*)>(lv_obj_del)(e.second);
 }
 void forget(){objects_.clear();}
private:
 struct Point{short x,y;};
 std::map<std::string,void*> objects_;
 // Not cleared by forget(): a line may still read its points until LVGL
 // deletes it with its host.
 std::map<std::string,std::array<Point,2>> points_;
};
}}
