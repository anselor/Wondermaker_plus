// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// LayerPopup: a popup on a display layer (normally the system layer). A
// dimmed backdrop over a surface (the whole display, or the current tab's
// content pane) holds panels; a tap on the backdrop outside every panel
// closes the popup without a callback. Rows and
// actions are tappable boxes with an id; a tap calls pressed(id) and the
// owner decides whether to close. Deleting the layer's content clears the
// popup.
#include "lv.hpp"
#include "status_glyph.hpp"
#include "surface.hpp"
#include <functional>
#include <string>
#include <utility>
#include <vector>
namespace wmp_ui { namespace native {
class LayerPopup {
public:
 std::function<void(const std::string&)> pressed;
 static constexpr std::uint32_t dim=0xff000000U;static constexpr int dim_opacity=96;
 // The system layer while it is shown, or null.
 static void*system_layer(){
  auto*display=lv::fn<void*(*)()>(lv_disp_get_default)();
  auto*layer=lv::fn<void*(*)(void*)>(lv_disp_get_layer_sys)(display);
  return lv::valid(layer)&&!lv::has_hidden_flag(layer)?layer:nullptr;
 }
 LayerPopup()=default;
 LayerPopup(const LayerPopup&)=delete;
 LayerPopup&operator=(const LayerPopup&)=delete;
 bool active()const{return lv::valid(root_);}
 void*root()const{return root_;}
 int width()const{return area_.w;}
 int height()const{return area_.h;}
 // The backdrop over the whole display on `layer`.
 bool open(void*layer){return open(surface::full_screen(layer));}
 // The backdrop over a surface; panels are placed in its coordinates.
 bool open(const surface::Area&area){
  close();if(!area.valid()||!lv::valid(area.parent))return false;
  auto*o=lv::fn<void*(*)(void*)>(lv_obj_create)(area.parent);if(!o)return false;
  for(auto property:{lv_obj_set_style_border_width,lv_obj_set_style_radius,lv_obj_set_style_pad_top,
                     lv_obj_set_style_pad_bottom,lv_obj_set_style_pad_left,lv_obj_set_style_pad_right})lv::style_value(o,property,0);
  lv::background(o,dim,dim_opacity);lv::place(o,area.x,area.y,area.w,area.h);
  lv::fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(o,2);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(o,16);
  if(!lv::on_event<LayerPopup,&LayerPopup::event>(o,lv::event_clicked,this)||
     !lv::on_event<LayerPopup,&LayerPopup::event>(o,lv::event_delete,this)){lv::fn<void(*)(void*)>(lv_obj_del)(o);return false;}
  root_=o;area_=area;return true;
 }
 void close(){auto*p=root_;root_=nullptr;ids_.clear();if(lv::valid(p))lv::fn<void(*)(void*)>(lv_obj_del)(p);}
 // A rounded box that swallows taps (they do not reach the backdrop).
 void*panel(void*parent,int x,int y,int w,int h,std::uint32_t colour){
  auto*o=glyph::shape(parent,x,y,w,h,colour,8);if(o)lv::fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(o,2);
  return o;
 }
 // A tappable box: a tap calls pressed(id).
 void*row(void*parent,const std::string&id,int x,int y,int w,int h,std::uint32_t colour){
  auto*o=panel(parent,x,y,w,h,colour);if(!o)return nullptr;
  if(!lv::on_event<LayerPopup,&LayerPopup::event>(o,lv::event_clicked,this))return nullptr;
  ids_.push_back({o,id});return o;
 }
 // A tappable box with a centred caption in the action font.
 void*action(void*parent,const std::string&id,const std::string&text,int x,int y,int w,int h,std::uint32_t colour){
  auto*b=panel(parent,x,y,w,h,colour);if(!b)return nullptr;
  auto*l=lv::fn<void*(*)(void*)>(lv_label_create)(b);if(!l)return nullptr;
  lv::caption(l,text,lv::theme::font_action,lv::theme::text);
  lv::fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(l,2,0);lv::place(l,0,(h-24)/2,w,28);
  if(!lv::on_event<LayerPopup,&LayerPopup::event>(b,lv::event_clicked,this))return nullptr;
  ids_.push_back({b,id});return b;
 }
 // A label; long_mode is the LVGL label long mode (0 wrap, 1 dots).
 void*label(void*parent,const std::string&text,int x,int y,int w,int h,std::uintptr_t font=lv::theme::font_body,int long_mode=0){
  auto*l=lv::fn<void*(*)(void*)>(lv_label_create)(parent);if(!l)return nullptr;
  lv::caption(l,text,font,lv::theme::text);lv::place(l,x,y,w,h);
  lv::fn<void(*)(void*,int)>(lv_label_set_long_mode)(l,long_mode);
  return l;
 }
 // The object of a row or action, or null.
 void*object(const std::string&id)const{for(const auto&e:ids_)if(e.second==id)return e.first;return nullptr;}
private:
 void*root_=nullptr;surface::Area area_;std::vector<std::pair<void*,std::string>> ids_;
 void event(void*e){
  auto*target=lv::event_target(e);
  if(lv::event_code(e)==lv::event_delete){if(target==root_){root_=nullptr;ids_.clear();}return;}
  if(target==root_){close();return;}
  for(const auto&entry:ids_)if(entry.first==target){const auto id=entry.second;if(pressed)pressed(id);return;}
 }
};
}}
